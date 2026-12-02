// Pseudo Scaler 86 - Intel 8086 CPU core (see i8086.h).
#include <vector>
#include <cstdint>
#include "core/i8086.h"

#include "core/state.h"

namespace vp {

static bool parity(uint8_t v)
{
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return !(v & 1);
}

void I8086::reset()
{
    for (auto& x : r) x = 0;
    for (auto& s : sreg) s = 0;
    sreg[CS] = 0xffff;
    ip = 0;
    flags_ = 0;
    seg_override_ = -1;
    rep_ = 0;
    halted_ = false;
    irq_ = false;
    nmi_pending_ = false;
    test_asserted_ = true;
    inhibit_irq_ = false;
}

uint16_t I8086::rw(int seg, uint16_t off)
{
    const uint32_t a = phys(seg, off);
    if (!(a & 1) && off != 0xffff) return bus_.read16(a);
    // odd address (or wrap inside the segment): two byte cycles
    cycles_ += 4;
    return uint16_t(bus_.read8(a) | (bus_.read8(phys(seg, uint16_t(off + 1))) << 8));
}

void I8086::ww(int seg, uint16_t off, uint16_t v)
{
    const uint32_t a = phys(seg, off);
    if (!(a & 1) && off != 0xffff) { bus_.write16(a, v); return; }
    cycles_ += 4;
    bus_.write8(a, uint8_t(v));
    bus_.write8(phys(seg, uint16_t(off + 1)), uint8_t(v >> 8));
}

void I8086::decode_modrm()
{
    const uint8_t m = fetch();
    modrm_.mod = m >> 6;
    modrm_.reg = (m >> 3) & 7;
    modrm_.rm = m & 7;
    if (modrm_.mod == 3) return;
    uint16_t off = 0;
    int seg = DS, ea = 0;
    switch (modrm_.rm) {
    case 0: off = uint16_t(r[BX] + r[SI]); ea = 7; break;
    case 1: off = uint16_t(r[BX] + r[DI]); ea = 8; break;
    case 2: off = uint16_t(r[BP] + r[SI]); seg = SS; ea = 8; break;
    case 3: off = uint16_t(r[BP] + r[DI]); seg = SS; ea = 7; break;
    case 4: off = r[SI]; ea = 5; break;
    case 5: off = r[DI]; ea = 5; break;
    case 6:
        if (modrm_.mod == 0) { off = fetchw(); ea = 6; }
        else { off = r[BP]; seg = SS; ea = 5; }
        break;
    case 7: off = r[BX]; ea = 5; break;
    }
    if (modrm_.mod == 1) { off = uint16_t(off + int8_t(fetch())); ea += 4; }
    else if (modrm_.mod == 2) { off = uint16_t(off + fetchw()); ea += 4; }
    if (seg_override_ >= 0) { seg = seg_override_; ea += 2; }
    modrm_.seg = seg;
    modrm_.off = off;
    cycles_ += ea;
}

void I8086::szp8(uint8_t v)
{
    setf(SF, v & 0x80);
    setf(ZF, v == 0);
    setf(PF, parity(v));
}

void I8086::szp16(uint16_t v)
{
    setf(SF, v & 0x8000);
    setf(ZF, v == 0);
    setf(PF, parity(uint8_t(v)));
}

uint32_t I8086::alu(int op, uint32_t a, uint32_t b, bool word)
{
    const uint32_t mask = word ? 0xffff : 0xff, msb = word ? 0x8000 : 0x80;
    uint32_t res = 0;
    switch (op) {
    case 0: case 2: { // ADD / ADC
        const uint32_t c = (op == 2 && getf(CF)) ? 1 : 0;
        res = a + b + c;
        setf(CF, res > mask);
        setf(AF, (a ^ b ^ res) & 0x10);
        setf(OF, (res ^ a) & (res ^ b) & msb);
        break;
    }
    case 3: case 5: case 7: { // SBB / SUB / CMP
        const uint32_t c = (op == 3 && getf(CF)) ? 1 : 0;
        res = a - b - c;
        setf(CF, (res & ~mask) != 0);
        setf(AF, (a ^ b ^ res) & 0x10);
        setf(OF, (a ^ b) & (a ^ res) & msb);
        break;
    }
    case 1: res = a | b; setf(CF | OF | AF, false); break;
    case 4: res = a & b; setf(CF | OF | AF, false); break;
    case 6: res = a ^ b; setf(CF | OF | AF, false); break;
    }
    res &= mask;
    if (word) szp16(uint16_t(res)); else szp8(uint8_t(res));
    return res;
}

uint32_t I8086::inc_dec(uint32_t a, bool dec, bool word)
{
    const uint32_t mask = word ? 0xffff : 0xff, msb = word ? 0x8000 : 0x80;
    const uint32_t res = (dec ? a - 1 : a + 1) & mask;
    setf(AF, (a ^ res) & 0x10);
    setf(OF, dec ? (a == msb) : (res == msb));
    if (word) szp16(uint16_t(res)); else szp8(uint8_t(res));
    return res;
}

uint32_t I8086::shift(int op, uint32_t v, int count, bool word)
{
    if (count == 0) return v;
    const int bits = word ? 16 : 8;
    const uint32_t mask = word ? 0xffff : 0xff, msb = word ? 0x8000 : 0x80;
    bool cf = getf(CF);
    bool of = getf(OF);
    if (op == 6) { // SETMO (undocumented): result all ones
        v = mask;
        setf(CF | OF | AF, false);
        if (word) szp16(uint16_t(v)); else szp8(uint8_t(v));
        return v;
    }
    for (int i = 0; i < count; ++i) {
        const uint32_t before = v;
        switch (op) {
        case 0: cf = (v & msb) != 0; v = ((v << 1) | (cf ? 1 : 0)) & mask; of = ((v & msb) != 0) != cf; break; // ROL
        case 1: cf = (v & 1) != 0; v = (v >> 1) | (cf ? msb : 0); of = ((v ^ (v << 1)) & msb) != 0; break;    // ROR
        case 2: { const bool c = (v & msb) != 0; v = ((v << 1) | (cf ? 1 : 0)) & mask; cf = c; of = ((v & msb) != 0) != cf; break; } // RCL
        case 3: { const bool c = (v & 1) != 0; v = (v >> 1) | (cf ? msb : 0); cf = c; of = ((v ^ (v << 1)) & msb) != 0; break; }    // RCR
        case 4: cf = (v & msb) != 0; v = (v << 1) & mask; of = ((v & msb) != 0) != cf; break;                  // SHL
        case 5: cf = (v & 1) != 0; v >>= 1; of = (before & msb) != 0; break;                                    // SHR
        case 7: cf = (v & 1) != 0; v = (v >> 1) | (v & msb); of = false; break;                                 // SAR
        }
        (void)bits;
    }
    setf(CF, cf);
    setf(OF, of);
    if (op >= 4) {
        if (word) szp16(uint16_t(v)); else szp8(uint8_t(v));
        setf(AF, false);
    }
    return v;
}

bool I8086::cond(int cc) const
{
    bool t = false;
    switch (cc >> 1) {
    case 0: t = getf(OF); break;
    case 1: t = getf(CF); break;
    case 2: t = getf(ZF); break;
    case 3: t = getf(CF) || getf(ZF); break;
    case 4: t = getf(SF); break;
    case 5: t = getf(PF); break;
    case 6: t = getf(SF) != getf(OF); break;
    case 7: t = getf(ZF) || (getf(SF) != getf(OF)); break;
    }
    return (cc & 1) ? !t : t;
}

void I8086::interrupt(uint8_t vec)
{
    push(flags());
    setf(IF | TF, false);
    push(sreg[CS]);
    push(ip);
    ip = bus_.read16(uint32_t(vec) * 4);
    sreg[CS] = bus_.read16(uint32_t(vec) * 4 + 2);
    cycles_ += 51;
}

void I8086::divide_error()
{
    // 8086: the saved IP points after the dividing instruction
    interrupt(0);
}

int I8086::run(int cycles)
{
    // keep the overshoot of the previous slice so the clock rate is exact
    remaining_ += cycles;
    if (remaining_ > cycles) remaining_ = cycles; // nothing owed after end_timeslice / idling
    int used = 0;
    while (remaining_ > 0) {
        const int c = step();
        used += c;
        remaining_ -= c;
    }
    return used;
}

int I8086::step()
{
    cycles_ = 0;
    if (nmi_pending_) {
        nmi_pending_ = false;
        halted_ = false;
        interrupt(2);
        total_ += uint64_t(cycles_);
        return cycles_;
    }
    if (!inhibit_irq_ && irq_ && getf(IF)) {
        if (irq_hold_) irq_ = false;
        halted_ = false;
        interrupt(irq_vector_);
        total_ += uint64_t(cycles_);
        return cycles_;
    }
    inhibit_irq_ = false;
    if (halted_) {
        // idle until an interrupt; burn the slice
        const int c = remaining_ > 0 ? remaining_ : 4;
        total_ += uint64_t(c);
        return c;
    }
    seg_override_ = -1;
    rep_ = 0;
    insn_ip_ = ip;
    uint8_t op;
    for (;;) {
        op = fetch();
        if (op == 0x26 || op == 0x2e || op == 0x36 || op == 0x3e) { seg_override_ = (op >> 3) & 3; cycles_ += 2; continue; }
        if (op == 0xf2 || op == 0xf3) { rep_ = op; cycles_ += 2; continue; }
        if (op == 0xf0 || op == 0xf1) { cycles_ += 2; continue; } // LOCK
        break;
    }
    cycles_ += exec(op);
    if (cycles_ <= 0) cycles_ = 1;
    total_ += uint64_t(cycles_);
    return cycles_;
}

int I8086::string_op(uint8_t op)
{
    const bool word = op & 1;
    const int d = getf(DF) ? (word ? -2 : -1) : (word ? 2 : 1);
    const int src_seg = seg_override_ >= 0 ? seg_override_ : DS;
    const int kind = (op >> 1) & 7; // 2 MOVS 3 CMPS 5 STOS 6 LODS 7 SCAS
    static const int base_t[8] = {0, 0, 18, 22, 0, 11, 12, 15};
    static const int rep_t[8] = {0, 0, 17, 22, 0, 10, 13, 15};
    if (!rep_) {
        // single
    } else {
        cycles_ += 9;
        if (r[CX] == 0) return 0;
    }
    for (;;) {
        switch (kind) {
        case 2: // MOVS
            if (word) ww(ES, r[DI], rw(src_seg, r[SI])); else wb(ES, r[DI], rb(src_seg, r[SI]));
            r[SI] = uint16_t(r[SI] + d); r[DI] = uint16_t(r[DI] + d);
            break;
        case 3: { // CMPS
            const uint32_t a = word ? rw(src_seg, r[SI]) : rb(src_seg, r[SI]);
            const uint32_t b = word ? rw(ES, r[DI]) : rb(ES, r[DI]);
            alu(7, a, b, word);
            r[SI] = uint16_t(r[SI] + d); r[DI] = uint16_t(r[DI] + d);
            break;
        }
        case 5: // STOS
            if (word) ww(ES, r[DI], r[AX]); else wb(ES, r[DI], uint8_t(r[AX]));
            r[DI] = uint16_t(r[DI] + d);
            break;
        case 6: // LODS
            if (word) r[AX] = rw(src_seg, r[SI]); else set_reg8(0, rb(src_seg, r[SI]));
            r[SI] = uint16_t(r[SI] + d);
            break;
        case 7: { // SCAS
            const uint32_t b = word ? rw(ES, r[DI]) : rb(ES, r[DI]);
            alu(7, word ? r[AX] : (r[AX] & 0xff), b, word);
            r[DI] = uint16_t(r[DI] + d);
            break;
        }
        }
        if (!rep_) return base_t[kind];
        cycles_ += rep_t[kind];
        r[CX] = uint16_t(r[CX] - 1);
        if (r[CX] == 0) return 0;
        if (kind == 3 || kind == 7) {
            if (rep_ == 0xf3 && !getf(ZF)) return 0;
            if (rep_ == 0xf2 && getf(ZF)) return 0;
        }
        if ((remaining_ > 0 && cycles_ >= remaining_) || (irq_ && getf(IF)) || nmi_pending_) {
            // resume later: re-execute this instruction with its prefixes
            ip = insn_ip_;
            return 0;
        }
    }
}

int I8086::group3(bool word)
{
    switch (modrm_.reg) {
    case 0: case 1: { // TEST
        const uint32_t a = word ? rm16() : rm8();
        const uint32_t b = word ? fetchw() : fetch();
        alu(4, a, b, word);
        return mem() ? 11 : 5;
    }
    case 2: // NOT
        if (word) set_rm16(uint16_t(~rm16())); else set_rm8(uint8_t(~rm8()));
        return mem() ? 16 : 3;
    case 3: { // NEG
        const uint32_t a = word ? rm16() : rm8();
        const uint32_t res = alu(5, 0, a, word);
        setf(CF, a != 0);
        if (word) set_rm16(uint16_t(res)); else set_rm8(uint8_t(res));
        return mem() ? 16 : 3;
    }
    case 4: // MUL
        if (word) {
            const uint32_t p = uint32_t(r[AX]) * rm16();
            r[AX] = uint16_t(p); r[DX] = uint16_t(p >> 16);
            setf(CF | OF, r[DX] != 0);
            szp16(r[AX]);
            return 124;
        } else {
            const uint16_t p = uint16_t((r[AX] & 0xff) * rm8());
            r[AX] = p;
            setf(CF | OF, (p & 0xff00) != 0);
            szp8(uint8_t(p));
            return 74;
        }
    case 5: // IMUL
        if (word) {
            const int32_t p = int32_t(int16_t(r[AX])) * int16_t(rm16());
            r[AX] = uint16_t(p); r[DX] = uint16_t(uint32_t(p) >> 16);
            setf(CF | OF, p != int32_t(int16_t(p)));
            szp16(r[AX]);
            return 134;
        } else {
            const int16_t p = int16_t(int8_t(r[AX]) * int8_t(rm8()));
            r[AX] = uint16_t(p);
            setf(CF | OF, p != int16_t(int8_t(p)));
            szp8(uint8_t(p));
            return 84;
        }
    case 6: // DIV
        if (word) {
            const uint16_t s = rm16();
            const uint32_t n = (uint32_t(r[DX]) << 16) | r[AX];
            if (s == 0 || n / s > 0xffff) { divide_error(); return 0; }
            r[AX] = uint16_t(n / s); r[DX] = uint16_t(n % s);
            return 150;
        } else {
            const uint8_t s = rm8();
            const uint16_t n = r[AX];
            if (s == 0 || n / s > 0xff) { divide_error(); return 0; }
            r[AX] = uint16_t(((n % s) << 8) | (n / s));
            return 85;
        }
    case 7: // IDIV
        if (word) {
            const int32_t s = int16_t(rm16());
            const int32_t n = int32_t((uint32_t(r[DX]) << 16) | r[AX]);
            if (s == 0) { divide_error(); return 0; }
            const int64_t q = int64_t(n) / s, rem = int64_t(n) % s;
            if (q > 0x7fff || q < -0x7fff) { divide_error(); return 0; }
            r[AX] = uint16_t(rep_ ? -q : q); // a REP prefix negates the quotient on the 8086
            r[DX] = uint16_t(rem);
            return 170;
        } else {
            const int32_t s = int8_t(rm8());
            const int32_t n = int16_t(r[AX]);
            if (s == 0) { divide_error(); return 0; }
            const int32_t q = n / s, rem = n % s;
            if (q > 0x7f || q < -0x7f) { divide_error(); return 0; }
            r[AX] = uint16_t(((rem & 0xff) << 8) | ((rep_ ? -q : q) & 0xff));
            return 101;
        }
    }
    return 0;
}

int I8086::exec(uint8_t op)
{
    // ALU block 00-3f
    if (op < 0x40 && (op & 7) < 6) {
        const int aop = op >> 3;
        const bool word = op & 1;
        const bool store = aop != 7;
        switch (op & 7) {
        case 0: case 1: { // r/m, reg
            decode_modrm();
            const uint32_t a = word ? rm16() : rm8();
            const uint32_t b = word ? r[modrm_.reg] : reg8(modrm_.reg);
            const uint32_t res = alu(aop, a, b, word);
            if (store) { if (word) set_rm16(uint16_t(res)); else set_rm8(uint8_t(res)); }
            return mem() ? (store ? 16 : 9) : 3;
        }
        case 2: case 3: { // reg, r/m
            decode_modrm();
            const uint32_t a = word ? r[modrm_.reg] : reg8(modrm_.reg);
            const uint32_t b = word ? rm16() : rm8();
            const uint32_t res = alu(aop, a, b, word);
            if (store) { if (word) r[modrm_.reg] = uint16_t(res); else set_reg8(modrm_.reg, uint8_t(res)); }
            return mem() ? 9 : 3;
        }
        case 4: { // AL, imm8
            const uint32_t res = alu(aop, r[AX] & 0xff, fetch(), false);
            if (store) set_reg8(0, uint8_t(res));
            return 4;
        }
        case 5: { // AX, imm16
            const uint32_t res = alu(aop, r[AX], fetchw(), true);
            if (store) r[AX] = uint16_t(res);
            return 4;
        }
        }
    }

    switch (op) {
    case 0x06: case 0x0e: case 0x16: case 0x1e: push(sreg[(op >> 3) & 3]); return 10;
    case 0x07: case 0x0f: case 0x17: case 0x1f:
        sreg[(op >> 3) & 3] = pop();
        if (op == 0x17) inhibit_irq_ = true;
        return 8;
    case 0x27: { // DAA
        const uint8_t al = uint8_t(r[AX]);
        const bool cf = getf(CF);
        uint8_t v = al;
        const bool af = getf(AF);
        if ((al & 0x0f) > 9 || af) { v = uint8_t(v + 6); setf(AF, true); } else setf(AF, false);
        if (al > (af ? 0x9f : 0x99) || cf) { v = uint8_t(v + 0x60); setf(CF, true); } else setf(CF, false);
        set_reg8(0, v);
        szp8(v);
        return 4;
    }
    case 0x2f: { // DAS
        const uint8_t al = uint8_t(r[AX]);
        const bool cf = getf(CF);
        uint8_t v = al;
        const bool af = getf(AF);
        if ((al & 0x0f) > 9 || af) { v = uint8_t(v - 6); setf(AF, true); } else setf(AF, false);
        if (al > (af ? 0x9f : 0x99) || cf) { v = uint8_t(v - 0x60); setf(CF, true); } else setf(CF, false);
        set_reg8(0, v);
        szp8(v);
        return 4;
    }
    case 0x37: case 0x3f: { // AAA / AAS
        const uint8_t al = uint8_t(r[AX]);
        if ((al & 0x0f) > 9 || getf(AF)) {
            if (op == 0x37) { set_reg8(0, uint8_t(al + 6)); set_reg8(4, uint8_t(reg8(4) + 1)); }
            else { set_reg8(0, uint8_t(al - 6)); set_reg8(4, uint8_t(reg8(4) - 1)); }
            setf(AF | CF, true);
        } else {
            setf(AF | CF, false);
        }
        set_reg8(0, uint8_t(reg8(0) & 0x0f));
        return 8;
    }
    }

    if (op >= 0x40 && op <= 0x4f) { r[op & 7] = uint16_t(inc_dec(r[op & 7], op >= 0x48, true)); return 3; }
    if (op >= 0x50 && op <= 0x57) {
        if ((op & 7) == SP) { const uint16_t v = uint16_t(r[SP] - 2); r[SP] = v; ww(SS, v, v); } // 8086 pushes the new SP
        else push(r[op & 7]);
        return 11;
    }
    if (op >= 0x58 && op <= 0x5f) { const uint16_t v = pop(); r[op & 7] = v; return 8; }
    if (op >= 0x60 && op <= 0x7f) { // Jcc (60-6f alias 70-7f on the 8086)
        const int8_t d = int8_t(fetch());
        if (cond(op & 0x0f)) { ip = uint16_t(ip + d); return 16; }
        return 4;
    }
    if (op >= 0x91 && op <= 0x97) { const uint16_t t = r[AX]; r[AX] = r[op & 7]; r[op & 7] = t; return 3; }
    if (op >= 0xb0 && op <= 0xb7) { set_reg8(op & 7, fetch()); return 4; }
    if (op >= 0xb8 && op <= 0xbf) { r[op & 7] = fetchw(); return 4; }
    if (op >= 0xd8 && op <= 0xdf) { decode_modrm(); if (mem()) (void)rb(modrm_.seg, modrm_.off); return 8; } // ESC

    switch (op) {
    case 0x80: case 0x81: case 0x82: case 0x83: {
        const bool word = op & 1;
        decode_modrm();
        const uint32_t a = word ? rm16() : rm8();
        uint32_t b;
        if (op == 0x81) b = fetchw();
        else if (op == 0x83) b = uint16_t(int16_t(int8_t(fetch())));
        else b = fetch();
        const uint32_t res = alu(modrm_.reg, a, b, word);
        if (modrm_.reg != 7) { if (word) set_rm16(uint16_t(res)); else set_rm8(uint8_t(res)); }
        return mem() ? (modrm_.reg != 7 ? 17 : 10) : 4;
    }
    case 0x84: case 0x85: {
        const bool word = op & 1;
        decode_modrm();
        alu(4, word ? rm16() : rm8(), word ? r[modrm_.reg] : reg8(modrm_.reg), word);
        return mem() ? 9 : 3;
    }
    case 0x86: case 0x87: {
        const bool word = op & 1;
        decode_modrm();
        if (word) { const uint16_t a = rm16(); set_rm16(r[modrm_.reg]); r[modrm_.reg] = a; }
        else { const uint8_t a = rm8(); set_rm8(reg8(modrm_.reg)); set_reg8(modrm_.reg, a); }
        return mem() ? 17 : 4;
    }
    case 0x88: decode_modrm(); set_rm8(reg8(modrm_.reg)); return mem() ? 9 : 2;
    case 0x89: decode_modrm(); set_rm16(r[modrm_.reg]); return mem() ? 9 : 2;
    case 0x8a: decode_modrm(); set_reg8(modrm_.reg, rm8()); return mem() ? 8 : 2;
    case 0x8b: decode_modrm(); r[modrm_.reg] = rm16(); return mem() ? 8 : 2;
    case 0x8c: decode_modrm(); set_rm16(sreg[modrm_.reg & 3]); return mem() ? 9 : 2;
    case 0x8d: decode_modrm(); if (mem()) r[modrm_.reg] = modrm_.off; return 2;
    case 0x8e:
        decode_modrm();
        sreg[modrm_.reg & 3] = rm16();
        if ((modrm_.reg & 3) == SS) inhibit_irq_ = true;
        return mem() ? 8 : 2;
    case 0x8f: { const uint16_t v = pop(); decode_modrm(); set_rm16(v); return mem() ? 17 : 8; }
    case 0x90: return 3;
    case 0x98: r[AX] = uint16_t(int16_t(int8_t(r[AX]))); return 2;
    case 0x99: r[DX] = (r[AX] & 0x8000) ? 0xffff : 0; return 5;
    case 0x9a: { const uint16_t o = fetchw(), s = fetchw(); push(sreg[CS]); push(ip); sreg[CS] = s; ip = o; return 28; }
    case 0x9b: // WAIT: spin until TEST is asserted
        if (!test_asserted_) { ip = insn_ip_; return remaining_ > 3 ? remaining_ : 3; }
        return 3;
    case 0x9c: push(flags()); return 10;
    case 0x9d: set_flags(pop()); return 8;
    case 0x9e: flags_ = uint16_t((flags_ & 0xff00) | ((r[AX] >> 8) & 0xd5)); return 4;
    case 0x9f: set_reg8(4, uint8_t(flags())); return 4;
    case 0xa0: set_reg8(0, rb(seg_override_ >= 0 ? seg_override_ : DS, fetchw())); return 10;
    case 0xa1: r[AX] = rw(seg_override_ >= 0 ? seg_override_ : DS, fetchw()); return 10;
    case 0xa2: wb(seg_override_ >= 0 ? seg_override_ : DS, fetchw(), uint8_t(r[AX])); return 10;
    case 0xa3: ww(seg_override_ >= 0 ? seg_override_ : DS, fetchw(), r[AX]); return 10;
    case 0xa4: case 0xa5: case 0xa6: case 0xa7: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf:
        return string_op(op);
    case 0xa8: alu(4, r[AX] & 0xff, fetch(), false); return 4;
    case 0xa9: alu(4, r[AX], fetchw(), true); return 4;
    case 0xc0: case 0xc2: { const uint16_t n = fetchw(); ip = pop(); r[SP] = uint16_t(r[SP] + n); return 20; }
    case 0xc1: case 0xc3: ip = pop(); return 16;
    case 0xc4: case 0xc5: {
        decode_modrm();
        const uint16_t o = rw(modrm_.seg, modrm_.off), s = rw(modrm_.seg, uint16_t(modrm_.off + 2));
        r[modrm_.reg] = o;
        sreg[op == 0xc4 ? ES : DS] = s;
        return 16;
    }
    case 0xc6: decode_modrm(); set_rm8(fetch()); return mem() ? 10 : 4;
    case 0xc7: decode_modrm(); set_rm16(fetchw()); return mem() ? 10 : 4;
    case 0xc8: case 0xca: { const uint16_t n = fetchw(); ip = pop(); sreg[CS] = pop(); r[SP] = uint16_t(r[SP] + n); return 25; }
    case 0xc9: case 0xcb: ip = pop(); sreg[CS] = pop(); return 26;
    case 0xcc: interrupt(3); return 1;
    case 0xcd: { const uint8_t v = fetch(); interrupt(v); return 1; }
    case 0xce: if (getf(OF)) { interrupt(4); return 2; } return 4;
    case 0xcf: ip = pop(); sreg[CS] = pop(); set_flags(pop()); return 32;
    case 0xd0: case 0xd1: case 0xd2: case 0xd3: {
        const bool word = op & 1;
        decode_modrm();
        const int count = (op & 2) ? (r[CX] & 0xff) : 1;
        const uint32_t v = word ? rm16() : rm8();
        const uint32_t res = shift(modrm_.reg, v, count, word);
        if (word) set_rm16(uint16_t(res)); else set_rm8(uint8_t(res));
        if (op & 2) return (mem() ? 20 : 8) + 4 * count;
        return mem() ? 15 : 2;
    }
    case 0xd4: { // AAM
        const uint8_t b = fetch();
        if (b == 0) { divide_error(); return 0; }
        const uint8_t al = uint8_t(r[AX]);
        set_reg8(4, uint8_t(al / b));
        set_reg8(0, uint8_t(al % b));
        szp8(uint8_t(r[AX]));
        setf(CF | OF | AF, false);
        return 83;
    }
    case 0xd5: { // AAD
        const uint8_t b = fetch();
        const uint32_t a = reg8(4) * uint32_t(b);
        const uint32_t res = alu(0, r[AX] & 0xff, a & 0xff, false);
        r[AX] = uint16_t(res & 0xff);
        return 60;
    }
    case 0xd6: set_reg8(0, getf(CF) ? 0xff : 0x00); return 4; // SALC
    case 0xd7: set_reg8(0, rb(seg_override_ >= 0 ? seg_override_ : DS, uint16_t(r[BX] + (r[AX] & 0xff)))); return 11;
    case 0xe0: case 0xe1: case 0xe2: case 0xe3: {
        const int8_t d = int8_t(fetch());
        bool jump;
        if (op == 0xe3) jump = r[CX] == 0;
        else {
            r[CX] = uint16_t(r[CX] - 1);
            jump = r[CX] != 0;
            if (op == 0xe0) jump = jump && !getf(ZF);
            if (op == 0xe1) jump = jump && getf(ZF);
        }
        if (jump) { ip = uint16_t(ip + d); return 18; }
        return 6;
    }
    case 0xe4: set_reg8(0, bus_.in8(fetch())); return 10;
    case 0xe5: { const uint8_t p = fetch(); r[AX] = uint16_t(bus_.in8(p) | (bus_.in8(uint16_t(p + 1)) << 8)); return 14; }
    case 0xe6: bus_.out8(fetch(), uint8_t(r[AX])); return 10;
    case 0xe7: { const uint8_t p = fetch(); bus_.out8(p, uint8_t(r[AX])); bus_.out8(uint16_t(p + 1), uint8_t(r[AX] >> 8)); return 14; }
    case 0xe8: { const uint16_t d = fetchw(); push(ip); ip = uint16_t(ip + d); return 19; }
    case 0xe9: { const uint16_t d = fetchw(); ip = uint16_t(ip + d); return 15; }
    case 0xea: { const uint16_t o = fetchw(), s = fetchw(); ip = o; sreg[CS] = s; return 15; }
    case 0xeb: { const int8_t d = int8_t(fetch()); ip = uint16_t(ip + d); return 15; }
    case 0xec: set_reg8(0, bus_.in8(r[DX])); return 8;
    case 0xed: r[AX] = uint16_t(bus_.in8(r[DX]) | (bus_.in8(uint16_t(r[DX] + 1)) << 8)); return 12;
    case 0xee: bus_.out8(r[DX], uint8_t(r[AX])); return 8;
    case 0xef: bus_.out8(r[DX], uint8_t(r[AX])); bus_.out8(uint16_t(r[DX] + 1), uint8_t(r[AX] >> 8)); return 12;
    case 0xf4: halted_ = true; return 2;
    case 0xf5: setf(CF, !getf(CF)); return 2;
    case 0xf6: decode_modrm(); return group3(false);
    case 0xf7: decode_modrm(); return group3(true);
    case 0xf8: setf(CF, false); return 2;
    case 0xf9: setf(CF, true); return 2;
    case 0xfa: setf(IF, false); return 2;
    case 0xfb: setf(IF, true); inhibit_irq_ = true; return 2;
    case 0xfc: setf(DF, false); return 2;
    case 0xfd: setf(DF, true); return 2;
    case 0xfe: { // INC/DEC r/m8 (other encodings are undefined)
        decode_modrm();
        const uint8_t v = rm8();
        if (modrm_.reg < 2) set_rm8(uint8_t(inc_dec(v, modrm_.reg == 1, false)));
        return mem() ? 15 : 3;
    }
    case 0xff: {
        decode_modrm();
        switch (modrm_.reg) {
        case 0: case 1: set_rm16(uint16_t(inc_dec(rm16(), modrm_.reg == 1, true))); return mem() ? 15 : 3;
        case 2: { const uint16_t t = rm16(); push(ip); ip = t; return mem() ? 21 : 16; }
        case 3: {
            const uint16_t o = rw(modrm_.seg, modrm_.off), s = rw(modrm_.seg, uint16_t(modrm_.off + 2));
            push(sreg[CS]); push(ip); sreg[CS] = s; ip = o;
            return 37;
        }
        case 4: ip = rm16(); return mem() ? 18 : 11;
        case 5: {
            const uint16_t o = rw(modrm_.seg, modrm_.off), s = rw(modrm_.seg, uint16_t(modrm_.off + 2));
            sreg[CS] = s; ip = o;
            return 24;
        }
        case 6: case 7: {
            if (!mem() && modrm_.rm == SP) { const uint16_t v = uint16_t(r[SP] - 2); r[SP] = v; ww(SS, v, v); }
            else { const uint16_t v = rm16(); push(v); }
            return mem() ? 16 : 11;
        }
        }
        return 2;
    }
    }
    return 2;
}

std::vector<uint8_t> I8086::save() const
{
    StateWriter w;
    w.tag("I8086-1");
    w.raw(r, sizeof r);
    w.raw(sreg, sizeof sreg);
    w.put(ip);
    w.put(flags_);
    w.put(halted_);
    w.put(irq_);
    w.put(irq_hold_);
    w.put(irq_vector_);
    w.put(nmi_pending_);
    w.put(test_asserted_);
    w.put(inhibit_irq_);
    w.put(total_);
    return w.data;
}

bool I8086::load(const std::vector<uint8_t>& d)
{
    StateReader rd(d);
    rd.expect("I8086-1");
    uint16_t rr[8], ss[4];
    for (auto& x : rr) rd.get(x);
    for (auto& x : ss) rd.get(x);
    uint16_t nip = 0, nf = 0;
    bool h = false, irq = false, hold = true, nmi = false, test = true, inh = false;
    uint8_t vec = 0;
    uint64_t tot = 0;
    rd.get(nip); rd.get(nf); rd.get(h); rd.get(irq); rd.get(hold); rd.get(vec); rd.get(nmi); rd.get(test); rd.get(inh); rd.get(tot);
    if (!rd.ok) return false;
    for (int i = 0; i < 8; ++i) r[i] = rr[i];
    for (int i = 0; i < 4; ++i) sreg[i] = ss[i];
    ip = nip; flags_ = nf; halted_ = h; irq_ = irq; irq_hold_ = hold; irq_vector_ = vec; nmi_pending_ = nmi;
    test_asserted_ = test; inhibit_irq_ = inh; total_ = tot;
    return true;
}

} // namespace vp
