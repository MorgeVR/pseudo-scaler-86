#include <vector>
#include <cstdint>
#include "core/m6809.h"

#include <cstring>

namespace vp {

void M6809::reset()
{
    const uint64_t t = r_.total;
    r_ = Regs{};
    r_.total = t;
    r_.dp = 0;
    r_.cc = CC_I | CC_F;
    r_.pc = rd16(0xfffe);
    irq_ = firq_ = nmi_ = false;
}

std::vector<uint8_t> M6809::save() const
{
    std::vector<uint8_t> v(sizeof(Regs) + 3);
    std::memcpy(v.data(), &r_, sizeof(Regs));
    v[sizeof(Regs)] = irq_;
    v[sizeof(Regs) + 1] = firq_;
    v[sizeof(Regs) + 2] = nmi_;
    return v;
}

bool M6809::load(const std::vector<uint8_t>& v)
{
    if (v.size() != sizeof(Regs) + 3) return false;
    std::memcpy(&r_, v.data(), sizeof(Regs));
    irq_ = v[sizeof(Regs)] != 0;
    firq_ = v[sizeof(Regs) + 1] != 0;
    nmi_ = v[sizeof(Regs) + 2] != 0;
    return true;
}

// ---------------------------------------------------------------------------
// flags / ALU
// ---------------------------------------------------------------------------
uint8_t M6809::add8(uint8_t a, uint8_t b, int c)
{
    const unsigned r = unsigned(a) + b + unsigned(c);
    uint8_t cc = uint8_t(r_.cc & ~(CC_H | CC_N | CC_Z | CC_V | CC_C));
    if ((a ^ b ^ r) & 0x10) cc |= CC_H;
    if (r & 0x80) cc |= CC_N;
    if (!(r & 0xff)) cc |= CC_Z;
    if ((a ^ b ^ 0x80) & (a ^ r) & 0x80) cc |= CC_V;
    if (r & 0x100) cc |= CC_C;
    r_.cc = cc;
    return uint8_t(r);
}

uint8_t M6809::sub8(uint8_t a, uint8_t b, int c)
{
    const unsigned r = unsigned(a) - b - unsigned(c);
    uint8_t cc = uint8_t(r_.cc & ~(CC_N | CC_Z | CC_V | CC_C));
    if (r & 0x80) cc |= CC_N;
    if (!(r & 0xff)) cc |= CC_Z;
    if ((a ^ b) & (a ^ r) & 0x80) cc |= CC_V;
    if (r & 0x100) cc |= CC_C;
    r_.cc = cc;
    return uint8_t(r);
}

uint16_t M6809::add16(uint16_t a, uint16_t b)
{
    const uint32_t r = uint32_t(a) + b;
    uint8_t cc = uint8_t(r_.cc & ~(CC_N | CC_Z | CC_V | CC_C));
    if (r & 0x8000) cc |= CC_N;
    if (!(r & 0xffff)) cc |= CC_Z;
    if ((a ^ b ^ 0x8000) & (a ^ r) & 0x8000) cc |= CC_V;
    if (r & 0x10000) cc |= CC_C;
    r_.cc = cc;
    return uint16_t(r);
}

uint16_t M6809::sub16(uint16_t a, uint16_t b)
{
    const uint32_t r = uint32_t(a) - b;
    uint8_t cc = uint8_t(r_.cc & ~(CC_N | CC_Z | CC_V | CC_C));
    if (r & 0x8000) cc |= CC_N;
    if (!(r & 0xffff)) cc |= CC_Z;
    if ((a ^ b) & (a ^ r) & 0x8000) cc |= CC_V;
    if (r & 0x10000) cc |= CC_C;
    r_.cc = cc;
    return uint16_t(r);
}

uint8_t M6809::rmw(int op, uint8_t m)
{
    uint8_t r = m;
    uint8_t& cc = r_.cc;
    switch (op & 0x0f) {
        case 0x0: // NEG
            r = uint8_t(0 - m);
            cc = uint8_t(cc & ~(CC_V | CC_C));
            if (m == 0x80) cc |= CC_V;
            if (m) cc |= CC_C;
            nz8(r);
            break;
        case 0x3: // COM
            r = uint8_t(~m);
            cc = uint8_t((cc & ~CC_V) | CC_C);
            nz8(r);
            break;
        case 0x4: // LSR
            r = uint8_t(m >> 1);
            cc = uint8_t((cc & ~CC_C) | (m & 1 ? CC_C : 0));
            nz8(r);
            break;
        case 0x6: // ROR
            r = uint8_t((m >> 1) | (cc & CC_C ? 0x80 : 0));
            cc = uint8_t((cc & ~CC_C) | (m & 1 ? CC_C : 0));
            nz8(r);
            break;
        case 0x7: // ASR
            r = uint8_t((m & 0x80) | (m >> 1));
            cc = uint8_t((cc & ~CC_C) | (m & 1 ? CC_C : 0));
            nz8(r);
            break;
        case 0x8: // ASL / LSL
            r = uint8_t(m << 1);
            cc = uint8_t(cc & ~(CC_C | CC_V));
            if (m & 0x80) cc |= CC_C;
            if ((m ^ (m << 1)) & 0x80) cc |= CC_V;
            nz8(r);
            break;
        case 0x9: // ROL
            r = uint8_t((m << 1) | (cc & CC_C ? 1 : 0));
            cc = uint8_t(cc & ~(CC_C | CC_V));
            if (m & 0x80) cc |= CC_C;
            if ((m ^ (m << 1)) & 0x80) cc |= CC_V;
            nz8(r);
            break;
        case 0xa: // DEC
            r = uint8_t(m - 1);
            cc = uint8_t((cc & ~CC_V) | (m == 0x80 ? CC_V : 0));
            nz8(r);
            break;
        case 0xc: // INC
            r = uint8_t(m + 1);
            cc = uint8_t((cc & ~CC_V) | (m == 0x7f ? CC_V : 0));
            nz8(r);
            break;
        case 0xd: // TST
            cc = uint8_t(cc & ~CC_V);
            nz8(m);
            break;
        case 0xf: // CLR
            r = 0;
            cc = uint8_t((cc & ~(CC_N | CC_V | CC_C)) | CC_Z);
            break;
        default: break; // undocumented 1 / 2 / 5 / b / e: treated as no-ops
    }
    return r;
}

bool M6809::cond(int op) const
{
    const uint8_t cc = r_.cc;
    const bool c = cc & CC_C, z = cc & CC_Z, n = cc & CC_N, v = cc & CC_V;
    switch (op & 0x0f) {
        case 0x0: return true;           // BRA
        case 0x1: return false;          // BRN
        case 0x2: return !(c || z);      // BHI
        case 0x3: return c || z;         // BLS
        case 0x4: return !c;             // BCC
        case 0x5: return c;              // BCS
        case 0x6: return !z;             // BNE
        case 0x7: return z;              // BEQ
        case 0x8: return !v;             // BVC
        case 0x9: return v;              // BVS
        case 0xa: return !n;             // BPL
        case 0xb: return n;              // BMI
        case 0xc: return n == v;         // BGE
        case 0xd: return n != v;         // BLT
        case 0xe: return !z && n == v;   // BGT
        default: return z || n != v;     // BLE
    }
}

uint16_t M6809::get_reg(int code) const
{
    switch (code & 0xf) {
        case 0x0: return d();
        case 0x1: return r_.x;
        case 0x2: return r_.y;
        case 0x3: return r_.u;
        case 0x4: return r_.s;
        case 0x5: return r_.pc;
        case 0x8: return uint16_t(0xff00 | r_.a);
        case 0x9: return uint16_t(0xff00 | r_.b);
        case 0xa: return uint16_t(0xff00 | r_.cc);
        case 0xb: return uint16_t(0xff00 | r_.dp);
        default: return 0xffff;
    }
}

void M6809::set_reg(int code, uint16_t v)
{
    switch (code & 0xf) {
        case 0x0: set_d(v); break;
        case 0x1: r_.x = v; break;
        case 0x2: r_.y = v; break;
        case 0x3: r_.u = v; break;
        case 0x4: r_.s = v; break;
        case 0x5: r_.pc = v; break;
        case 0x8: r_.a = uint8_t(v); break;
        case 0x9: r_.b = uint8_t(v); break;
        case 0xa: r_.cc = uint8_t(v); break;
        case 0xb: r_.dp = uint8_t(v); break;
        default: break;
    }
}

// ---------------------------------------------------------------------------
// stacks
// ---------------------------------------------------------------------------
int M6809::push_regs(uint16_t& sp, uint8_t m, bool user_stack)
{
    int n = 0;
    if (m & 0x80) { push16(sp, r_.pc); n += 2; }
    if (m & 0x40) { push16(sp, user_stack ? r_.s : r_.u); n += 2; }
    if (m & 0x20) { push16(sp, r_.y); n += 2; }
    if (m & 0x10) { push16(sp, r_.x); n += 2; }
    if (m & 0x08) { push8(sp, r_.dp); ++n; }
    if (m & 0x04) { push8(sp, r_.b); ++n; }
    if (m & 0x02) { push8(sp, r_.a); ++n; }
    if (m & 0x01) { push8(sp, r_.cc); ++n; }
    return n;
}

int M6809::pull_regs(uint16_t& sp, uint8_t m, bool user_stack)
{
    int n = 0;
    if (m & 0x01) { r_.cc = pull8(sp); ++n; }
    if (m & 0x02) { r_.a = pull8(sp); ++n; }
    if (m & 0x04) { r_.b = pull8(sp); ++n; }
    if (m & 0x08) { r_.dp = pull8(sp); ++n; }
    if (m & 0x10) { r_.x = pull16(sp); n += 2; }
    if (m & 0x20) { r_.y = pull16(sp); n += 2; }
    if (m & 0x40) { const uint16_t v = pull16(sp); if (user_stack) r_.s = v; else r_.u = v; n += 2; }
    if (m & 0x80) { r_.pc = pull16(sp); n += 2; }
    return n;
}

void M6809::push_all()
{
    r_.cc |= CC_E;
    push_regs(r_.s, 0xff, false);
}

// ---------------------------------------------------------------------------
// indexed addressing
// ---------------------------------------------------------------------------
uint16_t& M6809::ireg(uint8_t post)
{
    switch ((post >> 5) & 3) {
        case 0: return r_.x;
        case 1: return r_.y;
        case 2: return r_.u;
        default: return r_.s;
    }
}

uint16_t M6809::ea_indexed(int& cyc)
{
    const uint8_t post = fetch();
    if (!(post & 0x80)) { // 5-bit offset
        int off = post & 0x1f;
        if (off & 0x10) off -= 0x20;
        cyc += 1;
        return uint16_t(ireg(post) + off);
    }
    uint16_t& r = ireg(post);
    uint16_t ea = 0;
    switch (post & 0x0f) {
        case 0x0: ea = r; r = uint16_t(r + 1); cyc += 2; break;
        case 0x1: ea = r; r = uint16_t(r + 2); cyc += 3; break;
        case 0x2: r = uint16_t(r - 1); ea = r; cyc += 2; break;
        case 0x3: r = uint16_t(r - 2); ea = r; cyc += 3; break;
        case 0x4: ea = r; break;
        case 0x5: ea = uint16_t(r + int8_t(r_.b)); cyc += 1; break;
        case 0x6: ea = uint16_t(r + int8_t(r_.a)); cyc += 1; break;
        case 0x8: ea = uint16_t(r + int8_t(fetch())); cyc += 1; break;
        case 0x9: ea = uint16_t(r + fetch16()); cyc += 4; break;
        case 0xb: ea = uint16_t(r + d()); cyc += 4; break;
        case 0xc: { const int8_t o = int8_t(fetch()); ea = uint16_t(r_.pc + o); cyc += 1; break; }
        case 0xd: { const uint16_t o = fetch16(); ea = uint16_t(r_.pc + o); cyc += 5; break; }
        case 0xf: ea = fetch16(); cyc += 2; break; // only valid as [n16]
        default: ea = r; break;                    // undefined
    }
    if (post & 0x10) { // indirect
        ea = rd16(ea);
        cyc += 3;
    }
    return ea;
}

// ---------------------------------------------------------------------------
// interrupts
// ---------------------------------------------------------------------------
int M6809::interrupts()
{
    if (nmi_) {
        nmi_ = false;
        if (r_.waiting != 1) push_all();
        r_.waiting = 0;
        r_.cc |= CC_I | CC_F;
        r_.pc = rd16(0xfffc);
        return 19;
    }
    if (firq_ && !(r_.cc & CC_F)) {
        firq_ = false;
        if (r_.waiting == 1) {
            // CWAI already stacked everything with E set
        } else {
            r_.cc &= uint8_t(~CC_E);
            push16(r_.s, r_.pc);
            push8(r_.s, r_.cc);
        }
        r_.waiting = 0;
        r_.cc |= CC_I | CC_F;
        r_.pc = rd16(0xfff6);
        return 10;
    }
    if (irq_ && !(r_.cc & CC_I)) {
        irq_ = false;
        if (r_.waiting != 1) push_all();
        r_.waiting = 0;
        r_.cc |= CC_I;
        r_.pc = rd16(0xfff8);
        return 19;
    }
    return 0;
}

int M6809::run(int cycles)
{
    int done = 0;
    while (done < cycles) done += step();
    return done;
}

int M6809::step()
{
    int c = interrupts();
    if (c) { r_.total += uint64_t(c); return c; }
    if (r_.waiting == 2) { // SYNC: any request (even masked) ends it
        if (irq_ || firq_ || nmi_) r_.waiting = 0;
        else { r_.total += 1; return 1; }
    }
    if (r_.waiting == 1) { r_.total += 1; return 1; } // CWAI: until an unmasked interrupt
    const uint8_t op = fetch();
    if (op == 0x10) c = exec_page2(fetch());
    else if (op == 0x11) c = exec_page3(fetch());
    else c = exec_page0(op);
    r_.total += uint64_t(c);
    return c;
}

// ---------------------------------------------------------------------------
// page 0
// ---------------------------------------------------------------------------
int M6809::exec_page0(uint8_t op)
{
    int cyc = 0;
    const int hi = op >> 4, lo = op & 0x0f;

    // memory read-modify-write group: 0x (direct), 6x (indexed), 7x (extended)
    if (hi == 0x0 || hi == 0x6 || hi == 0x7) {
        uint16_t ea;
        if (hi == 0x0) { ea = ea_direct(); cyc = 6; }
        else if (hi == 0x6) { cyc = 6; ea = ea_indexed(cyc); }
        else { ea = ea_extended(); cyc = 7; }
        if (lo == 0xe) { r_.pc = ea; return cyc - 3; } // JMP: 3 / 3+ / 4
        const uint8_t m = rd(ea);
        const uint8_t r = rmw(lo, m);
        if (lo != 0xd) wr(ea, r); // TST does not write
        return cyc;
    }
    if (hi == 0x4) { r_.a = rmw(lo, r_.a); return 2; }
    if (hi == 0x5) { r_.b = rmw(lo, r_.b); return 2; }
    if (hi == 0x2) { // short branches
        const int8_t o = int8_t(fetch());
        if (cond(lo)) r_.pc = uint16_t(r_.pc + o);
        return 3;
    }

    switch (op) {
        case 0x12: return 2;                                      // NOP
        case 0x13: r_.waiting = 2; return 4;                      // SYNC
        case 0x16: { const uint16_t o = fetch16(); r_.pc = uint16_t(r_.pc + o); return 5; } // LBRA
        case 0x17: { const uint16_t o = fetch16(); push16(r_.s, r_.pc); r_.pc = uint16_t(r_.pc + o); return 9; } // LBSR
        case 0x19: { // DAA
            uint8_t cf = 0;
            const uint8_t a = r_.a, msn = a & 0xf0, lsn = a & 0x0f;
            if (lsn > 9 || (r_.cc & CC_H)) cf |= 0x06;
            if (msn > 0x80 && lsn > 9) cf |= 0x60;
            if (msn > 0x90 || (r_.cc & CC_C)) cf |= 0x60;
            const unsigned t = unsigned(cf) + a;
            r_.a = uint8_t(t);
            r_.cc = uint8_t(r_.cc & ~CC_V);
            if (t & 0x100) r_.cc |= CC_C;
            nz8(r_.a);
            return 2;
        }
        case 0x1a: r_.cc |= fetch(); return 3;                    // ORCC
        case 0x1c: r_.cc &= fetch(); return 3;                    // ANDCC
        case 0x1d: r_.a = (r_.b & 0x80) ? 0xff : 0x00; nz16(d()); r_.cc &= uint8_t(~CC_V); return 2; // SEX
        case 0x1e: { // EXG
            const uint8_t p = fetch();
            const uint16_t a = get_reg(p >> 4), b = get_reg(p & 0xf);
            set_reg(p >> 4, b);
            set_reg(p & 0xf, a);
            return 8;
        }
        case 0x1f: { const uint8_t p = fetch(); set_reg(p & 0xf, get_reg(p >> 4)); return 6; } // TFR
        case 0x30: cyc = 4; r_.x = ea_indexed(cyc); r_.cc = uint8_t((r_.cc & ~CC_Z) | (r_.x ? 0 : CC_Z)); return cyc; // LEAX
        case 0x31: cyc = 4; r_.y = ea_indexed(cyc); r_.cc = uint8_t((r_.cc & ~CC_Z) | (r_.y ? 0 : CC_Z)); return cyc; // LEAY
        case 0x32: cyc = 4; r_.s = ea_indexed(cyc); return cyc;  // LEAS
        case 0x33: cyc = 4; r_.u = ea_indexed(cyc); return cyc;  // LEAU
        case 0x34: { const uint8_t m = fetch(); return 5 + push_regs(r_.s, m, false); } // PSHS
        case 0x35: { const uint8_t m = fetch(); return 5 + pull_regs(r_.s, m, false); } // PULS
        case 0x36: { const uint8_t m = fetch(); return 5 + push_regs(r_.u, m, true); }  // PSHU
        case 0x37: { const uint8_t m = fetch(); return 5 + pull_regs(r_.u, m, true); }  // PULU
        case 0x39: r_.pc = pull16(r_.s); return 5;               // RTS
        case 0x3a: r_.x = uint16_t(r_.x + r_.b); return 3;        // ABX
        case 0x3b: { // RTI
            r_.cc = pull8(r_.s);
            if (r_.cc & CC_E) { pull_regs(r_.s, 0xfe, false); return 15; }
            r_.pc = pull16(r_.s);
            return 6;
        }
        case 0x3c: r_.cc &= fetch(); push_all(); r_.waiting = 1; return 20; // CWAI
        case 0x3d: { // MUL
            const uint16_t r = uint16_t(r_.a * r_.b);
            set_d(r);
            r_.cc = uint8_t(r_.cc & ~(CC_Z | CC_C));
            if (!r) r_.cc |= CC_Z;
            if (r & 0x80) r_.cc |= CC_C;
            return 11;
        }
        case 0x3f: push_all(); r_.cc |= CC_I | CC_F; r_.pc = rd16(0xfffa); return 19; // SWI
        default: break;
    }

    // 8x..Fx: accumulator and 16-bit register operations
    if (hi >= 0x8) {
        const bool is_b = hi >= 0xc;
        const int mode = hi & 3; // 0 imm, 1 direct, 2 indexed, 3 extended
        uint8_t& acc = is_b ? r_.b : r_.a;
        // 16-bit immediates: 83 8C 8E C3 CC CE
        const bool wide = lo == 0x3 || lo == 0xc || lo == 0xe || (lo == 0xd && is_b) || (lo == 0xf);
        uint16_t ea = 0;
        auto addr = [&](int base_dir, int base_idx, int base_ext) {
            if (mode == 1) { ea = ea_direct(); cyc = base_dir; }
            else if (mode == 2) { cyc = base_idx; ea = ea_indexed(cyc); }
            else { ea = ea_extended(); cyc = base_ext; }
        };
        auto op8 = [&]() -> uint8_t {
            if (mode == 0) { cyc = 2; return fetch(); }
            addr(4, 4, 5);
            return rd(ea);
        };
        auto op16 = [&](int imm, int dir, int idx, int ext) -> uint16_t {
            if (mode == 0) { cyc = imm; return fetch16(); }
            addr(dir, idx, ext);
            return rd16(ea);
        };
        (void)wide;
        switch (lo) {
            case 0x0: acc = sub8(acc, op8(), 0); return cyc;                                    // SUB
            case 0x1: sub8(acc, op8(), 0); return cyc;                                          // CMP
            case 0x2: acc = sub8(acc, op8(), r_.cc & CC_C ? 1 : 0); return cyc;                 // SBC
            case 0x3: { // SUBD / ADDD
                const uint16_t m = op16(4, 6, 6, 7);
                set_d(is_b ? add16(d(), m) : sub16(d(), m));
                return cyc;
            }
            case 0x4: acc &= op8(); nz8(acc); r_.cc &= uint8_t(~CC_V); return cyc;              // AND
            case 0x5: { const uint8_t r = uint8_t(acc & op8()); nz8(r); r_.cc &= uint8_t(~CC_V); return cyc; } // BIT
            case 0x6: acc = op8(); nz8(acc); r_.cc &= uint8_t(~CC_V); return cyc;               // LD
            case 0x7: { // ST
                if (mode == 0) return 2; // illegal
                addr(4, 4, 5);
                wr(ea, acc);
                nz8(acc);
                r_.cc &= uint8_t(~CC_V);
                return cyc;
            }
            case 0x8: acc ^= op8(); nz8(acc); r_.cc &= uint8_t(~CC_V); return cyc;              // EOR
            case 0x9: acc = add8(acc, op8(), r_.cc & CC_C ? 1 : 0); return cyc;                 // ADC
            case 0xa: acc |= op8(); nz8(acc); r_.cc &= uint8_t(~CC_V); return cyc;              // OR
            case 0xb: acc = add8(acc, op8(), 0); return cyc;                                    // ADD
            case 0xc:
                if (!is_b) { sub16(r_.x, op16(4, 6, 6, 7)); return cyc; }                       // CMPX
                set_d(op16(3, 5, 5, 6)); nz16(d()); r_.cc &= uint8_t(~CC_V); return cyc;        // LDD
            case 0xd:
                if (!is_b) { // BSR / JSR
                    if (mode == 0) { const int8_t o = int8_t(fetch()); push16(r_.s, r_.pc); r_.pc = uint16_t(r_.pc + o); return 7; }
                    addr(7, 7, 8);
                    push16(r_.s, r_.pc);
                    r_.pc = ea;
                    return cyc;
                }
                if (mode == 0) return 2; // illegal
                addr(5, 5, 6);                                                                   // STD
                wr16(ea, d());
                nz16(d());
                r_.cc &= uint8_t(~CC_V);
                return cyc;
            case 0xe: { // LDX / LDU
                const uint16_t v = op16(3, 5, 5, 6);
                (is_b ? r_.u : r_.x) = v;
                nz16(v);
                r_.cc &= uint8_t(~CC_V);
                return cyc;
            }
            case 0xf: { // STX / STU
                if (mode == 0) return 2; // illegal
                addr(5, 5, 6);
                const uint16_t v = is_b ? r_.u : r_.x;
                wr16(ea, v);
                nz16(v);
                r_.cc &= uint8_t(~CC_V);
                return cyc;
            }
        }
    }
    return 2; // undefined opcode: skip
}

// ---------------------------------------------------------------------------
// page 2 (0x10 prefix): long branches, SWI2, CMPD / CMPY, LDY / STY, LDS / STS
// ---------------------------------------------------------------------------
int M6809::exec_page2(uint8_t op)
{
    int cyc = 0;
    if ((op & 0xf0) == 0x20) {
        const uint16_t o = fetch16();
        if (cond(op)) { r_.pc = uint16_t(r_.pc + o); return 6; }
        return 5;
    }
    if (op == 0x3f) { push_all(); r_.pc = rd16(0xfff4); return 20; } // SWI2
    const int hi = op >> 4, lo = op & 0x0f;
    if (hi < 0x8) return 2;
    const int mode = hi & 3;
    uint16_t ea = 0;
    auto addr = [&](int dir, int idx, int ext) {
        if (mode == 1) { ea = ea_direct(); cyc = dir; }
        else if (mode == 2) { cyc = idx; ea = ea_indexed(cyc); }
        else { ea = ea_extended(); cyc = ext; }
    };
    auto op16 = [&](int imm, int dir, int idx, int ext) -> uint16_t {
        if (mode == 0) { cyc = imm; return fetch16(); }
        addr(dir, idx, ext);
        return rd16(ea);
    };
    const bool is_s = hi >= 0xc;
    switch (lo) {
        case 0x3: if (!is_s) { sub16(d(), op16(5, 7, 7, 8)); return cyc; } break;   // CMPD
        case 0xc: if (!is_s) { sub16(r_.y, op16(5, 7, 7, 8)); return cyc; } break;  // CMPY
        case 0xe: { // LDY / LDS
            const uint16_t v = op16(4, 6, 6, 7);
            (is_s ? r_.s : r_.y) = v;
            nz16(v);
            r_.cc &= uint8_t(~CC_V);
            return cyc;
        }
        case 0xf: { // STY / STS
            if (mode == 0) return 2;
            addr(6, 6, 7);
            const uint16_t v = is_s ? r_.s : r_.y;
            wr16(ea, v);
            nz16(v);
            r_.cc &= uint8_t(~CC_V);
            return cyc;
        }
        default: break;
    }
    return 2;
}

// page 3 (0x11 prefix): SWI3, CMPU / CMPS
int M6809::exec_page3(uint8_t op)
{
    int cyc = 0;
    if (op == 0x3f) { push_all(); r_.pc = rd16(0xfff2); return 20; } // SWI3
    const int hi = op >> 4, lo = op & 0x0f;
    if (hi < 0x8 || hi >= 0xc) return 2;
    const int mode = hi & 3;
    uint16_t m;
    if (mode == 0) { cyc = 5; m = fetch16(); }
    else if (mode == 1) { cyc = 7; m = rd16(ea_direct()); }
    else if (mode == 2) { cyc = 7; m = rd16(ea_indexed(cyc)); }
    else { cyc = 8; m = rd16(ea_extended()); }
    if (lo == 0x3) sub16(r_.u, m);       // CMPU
    else if (lo == 0xc) sub16(r_.s, m);  // CMPS
    return cyc;
}

} // namespace vp
