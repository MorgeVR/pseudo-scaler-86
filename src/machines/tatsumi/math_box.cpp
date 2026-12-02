#include <vector>
#include <cstdint>
#include "machines/tatsumi/math_box.h"

namespace vp::tatsumi {

// ---------------------------------------------------------------------------
// SN74S516
// ---------------------------------------------------------------------------
// State transitions per instruction (0-7); 0xff = not a valid state. The
// model has no intermediate states between the last input and the result.
static const uint8_t state_table[16][8] = {
    {4, 4, 4, 4, 5, 1, 1, 0},
    {4, 4, 4, 4, 5, 5, 3, 0},
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
    {4, 4, 4, 4, 5, 5, 11, 0},
    {8, 8, 8, 8, 8, 8, 8, 8},
    {10, 10, 10, 10, 10, 10, 10, 10},
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
    {4, 4, 4, 4, 5, 0, 1, 0},
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
    {4, 4, 4, 4, 4, 5, 1, 0},
    {4, 4, 4, 4, 5, 5, 1, 0},
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
    {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
};

void SN74S516::multiply()
{
    const uint32_t p = uint32_t(int32_t(X) * int32_t(Y));
    const uint32_t acc = uint32_t(zw());
    switch (code) {
    case 0: case 0x60: set_zw(int32_t(p)); break;
    case 2: case 0x62: case 0x6660: set_zw(int32_t(acc + p)); break;
    case 3: case 0x63: set_zw(int32_t(acc - p)); break;
    case 0x61: set_zw(int32_t(0u - p)); break;
    case 0x660: set_zw(int32_t(p + (acc & 0xffff0000u))); break;
    case 0x661: case 0x662: set_zw(int32_t((0u - p) + (acc & 0xffff0000u))); break;
    default: break;
    }
    zwfl = 0;
}

void SN74S516::divide()
{
    if (X == 0) {
        Z = int16_t(-1);
        W = 0xffff;
        zwfl = 0;
        return;
    }
    int32_t z = 0, w = 0;
    switch (code) {
    case 4: case 0x664: {
        const int64_t n = zw();
        z = int32_t(n / X);
        w = int32_t(n % X);
        break;
    }
    case 0x6664:
        z = int32_t(W) / X;
        w = int32_t(W) % X;
        break;
    default: break;
    }
    if (z > 0xffff) z |= 0xff00; // divide overflow (only seen in the chip test)
    Z = int16_t(z);
    W = uint16_t(w);
    zwfl = 0;
}

void SN74S516::update(int ins)
{
    uint8_t s = state < 16 ? state_table[state][ins & 7] : 0xff;
    if (s == 0xff) s = 0;
    state = s;
    if (state == 4) { multiply(); state = 8; }
    else if (state == 5) { divide(); state = 10; }
}

void SN74S516::kick(uint16_t& data, int ins)
{
    auto read_zw = [&] { data = zwfl ? W : uint16_t(Z); zwfl ^= 1; };
    auto seq = [&] { code = (code << 4) | ins; };
    switch (state) {
    case 0:
        code = 0; seq();
        if (ins < 4) { Y = int16_t(data); update(ins); }
        else if (ins == 4) update(ins);
        else if (ins < 7) { X = int16_t(data); update(ins); }
        else read_zw();
        break;
    case 8: case 10:
        code = 0; seq();
        if (ins < 4) { Y = int16_t(data); update(ins); }
        else if (ins == 4 || ins == 5) update(ins);
        else if (ins == 6) { X = int16_t(data); update(ins); }
        else { read_zw(); update(ins); }
        break;
    case 1:
        if (code == 0x6666) code = 0; // incomplete sequence
        seq();
        if (ins < 4) { Y = int16_t(data); update(ins); }
        else if (ins < 6) update(ins);
        else if (ins == 6) { Z = int16_t(data); update(ins); }
        else update(ins);
        break;
    case 3:
        seq();
        if (ins < 4) { Y = int16_t(data); update(ins); }
        else if (ins == 4) { W = data; update(ins); }
        else if (ins == 5) update(ins);
        else if (ins == 6) { W = data; update(ins); }
        else { read_zw(); update(ins); }
        break;
    case 11:
        seq();
        if (ins < 4) { Y = int16_t(data); update(ins); }
        else if (ins < 7) update(ins);
        else { Z = 0; update(ins); } // 6667: load X, Z, W, clear Z
        break;
    default:
        state = 0;
        break;
    }
}

// ---------------------------------------------------------------------------
// Buggy Boy sequencer
// ---------------------------------------------------------------------------
namespace {
constexpr uint16_t INSLD = 0x100, CNTST = 0x80, RADCHG = 0x20, DSEL = 0x03;
enum { MUX_MULEN, MUX_PPSEN, MUX_PSSEN, MUX_LMSEL, MUX_DPROE, MUX_PPOE, MUX_INSCL, MUX_ILDEN };
inline uint16_t ror16(uint16_t v, int s) { return uint16_t((v >> s) | (v << (16 - s))); }
inline uint16_t rol16(uint16_t v, int s) { return uint16_t((v << s) | (v >> (16 - s))); }
inline int reverse_nibble(int n) { return ((n & 1) << 3) | ((n & 2) << 1) | ((n & 4) >> 1) | ((n & 8) >> 3); }
inline bool lhien(uint16_t a) { return !(a & 0x80); }
inline bool lloen(uint16_t a) { return !(a & 0x40); }
inline bool go_en(uint16_t a) { return !(a & 0x4000); }
} // namespace

void BuggyBoyMath::reset()
{
    if (orig_) au_ = *orig_;
    sn = SN74S516{};
    cpulatch = promaddr = inslatch = 0;
    mux = 0;
    ppshift = 0;
    i0ff = 0;
    retval = 0;
}

int BuggyBoyMath::ins_with_i0() const
{
    int ins = inslatch & 7;
    if (!(ins & 4) && i0ff) ins |= int(i0ff);
    return ins;
}

uint16_t BuggyBoyMath::datarom_addr() const
{
    uint16_t addr = uint16_t(((inslatch & 0x1c00) << 1) | (ppshift & 0xff));
    if ((inslatch >> 8) & RADCHG) addr |= ppshift & 0x0700;
    else addr |= (promaddr << 3) & 0x0700;
    return addr & 0x3fff;
}

void BuggyBoyMath::update_state()
{
    for (;;) {
        const uint16_t p = prom(promaddr);
        bool go = false;
        if (!go_en(inslatch) && go_en(p)) go = true;
        else if (go_en(inslatch) && go_en(p) && lhien(inslatch) && lloen(p)) go = true;

        inslatch = p & 0x7fff;
        mux = (inslatch >> 3) & 7;
        if (mux == MUX_INSCL) i0ff = 0;

        if (go) {
            const int ins = ins_with_i0();
            if (mux == MUX_DPROE) {
                const uint32_t a = datarom_addr();
                uint16_t d = au_word(a);
                sn.kick(d, ins);
                au_[a * 2] = uint8_t(d); au_[a * 2 + 1] = uint8_t(d >> 8); // a ZW read lands on the bus
            } else if (mux == MUX_PPOE) {
                sn.kick(ppshift, ins);
            } else if (lhien(inslatch) || lloen(inslatch)) {
                uint16_t data = 0;
                sn.kick(data, ins);
                if (lhien(inslatch) && lloen(inslatch)) ppshift = data;
                else if (mux == MUX_LMSEL) {
                    if (lloen(inslatch)) ppshift = uint16_t((ppshift & 0x000f) | (data & 0xfff0));
                    else ppshift = uint16_t((ppshift & 0xfff0) | (data & 0x000f));
                } else {
                    if (lloen(inslatch)) ppshift = uint16_t((ppshift & 0x0fff) | (data & 0xf000));
                    else ppshift = uint16_t((ppshift & 0xf000) | (data & 0x0fff));
                }
            } else if (mux == MUX_PPSEN) {
                sn.kick(ppshift, ins);
            } else {
                uint16_t data = 0xffff; // bus pull-ups
                sn.kick(data, ins);
            }
        }

        const int dsel = (inslatch >> 8) & DSEL;
        if (dsel == 1) ppshift = ror16(ppshift, 4);
        else if (dsel == 2) ppshift = rol16(ppshift, 4);

        if (p & 0x8000) break;
        inc_prom();
    }
}

void BuggyBoyMath::ps_shift(uint16_t value)
{
    if (((inslatch >> 8) & DSEL) != 3) return;
    uint16_t v = ppshift;
    if (value & 0x3800) {
        int shift = (value >> 11) & 7;
        while (shift) { v = ror16(v, 1); shift >>= 1; }
    } else {
        int shift = reverse_nibble((value >> 7) & 0xf) >> 1;
        while (shift) { v = rol16(v, 1); shift >>= 1; }
    }
    ppshift = v;
}

uint16_t BuggyBoyMath::math_r(uint32_t offset)
{
    if (offset < 0x400) {
        const int ins = (offset & 0x200) ? ins_with_i0() : int((offset >> 1) & 7);
        sn.kick(retval, ins);
    } else if (offset < 0x800) {
        retval = ppshift;
    } else if ((offset & 0xc00) == 0xc00) {
        const uint32_t a = datarom_addr();
        retval = au_word(a);
        if (mux == MUX_PPSEN) ppshift = retval;
        if (offset < 0xe00 && mux != MUX_ILDEN) { inc_prom(); update_state(); }
    } else {
        retval = (mux == MUX_PPSEN) ? ppshift : 0xffff;
    }
    if (offset & INSLD) { promaddr = uint16_t((offset << 2) & 0x1ff); update_state(); }
    else if (offset & CNTST) { inc_prom(); update_state(); }
    return retval;
}

void BuggyBoyMath::math_w(uint32_t offset, uint16_t data)
{
    cpulatch = data;
    if (offset < 0x400) {
        const int ins = (offset & 0x200) ? ins_with_i0() : int((offset >> 1) & 7);
        sn.kick(cpulatch, ins);
    } else if ((offset & 0xc00) == 0x400) {
        ppshift = cpulatch;
    } else if ((offset & 0xc00) == 0x800) {
        ps_shift(cpulatch);
    }
    if (offset & INSLD) { promaddr = uint16_t((offset << 2) & 0x1ff); update_state(); }
    else if (offset & CNTST) { inc_prom(); update_state(); }
}

void BuggyBoyMath::latch_input(uint16_t value)
{
    cpulatch = value;
    if (mux == MUX_ILDEN) i0ff = (cpulatch & (1 << 14)) ? 1 : 0;
    else if (mux == MUX_MULEN) sn.kick(cpulatch, ins_with_i0());
    else if (mux == MUX_PPSEN) ppshift = cpulatch;
    else if (mux == MUX_PSSEN) ps_shift(cpulatch);
    if (mux != MUX_ILDEN) { inc_prom(); update_state(); }
}

uint16_t BuggyBoyMath::spcs_rom_r(uint32_t offset)
{
    const uint32_t a = 0xfd000 + (offset & 0x3ffe);
    latch_input(uint16_t((*rom_)[a] | ((*rom_)[a + 1] << 8)));
    return cpulatch;
}

uint16_t BuggyBoyMath::spcs_ram_r(uint32_t offset)
{
    latch_input(ram_[(offset >> 1) & 0x3ff]);
    return cpulatch;
}

void BuggyBoyMath::save(StateWriter& w) const
{
    w.put(sn);
    w.put(cpulatch); w.put(promaddr); w.put(inslatch); w.put(mux); w.put(ppshift); w.put(i0ff); w.put(retval);
    w.blob(au_);
}

void BuggyBoyMath::load(StateReader& r)
{
    r.get(sn);
    r.get(cpulatch); r.get(promaddr); r.get(inslatch); r.get(mux); r.get(ppshift); r.get(i0ff); r.get(retval);
    std::vector<uint8_t> au;
    r.blob(au);
    if (r.ok && au.size() == au_.size()) au_ = au;
}

// ---------------------------------------------------------------------------
// TX-1 sequencer
// ---------------------------------------------------------------------------
namespace {
enum { T_MULEN, T_PPSEN, T_PSSEN, T_LMSEL, T_DSELOE, T_INSCL = 6, T_ILDEN };
inline int b(int v, int n) { return (v >> n) & 1; }
inline uint16_t swap16(uint16_t v) { return uint16_t((v << 8) | (v >> 8)); }
} // namespace

void TX1Math::reset()
{
    sn = SN74S516{};
    cpulatch = promaddr = inslatch = 0;
    mux = 0; ppshift = 0; i0ff = 0; retval = 0; muxlatch = 0;
}

int TX1Math::ins_with_i0() const
{
    int ins = inslatch & 7;
    if (!(ins & 4) && i0ff) ins |= int(i0ff);
    return ins;
}

uint16_t TX1Math::datarom_addr() const
{
    uint16_t addr = uint16_t(((inslatch & 0x1c00) << 1) | (ppshift & 0xff));
    if ((inslatch >> 8) & RADCHG) addr |= ppshift & 0x0700;
    else addr |= (promaddr << 3) & 0x0700;
    return addr & 0x3fff;
}

int TX1Math::o4() const
{
    const int dsel = (inslatch >> 8) & DSEL;
    const int tfad = (inslatch & 0x1c00) << 1;
    const int sd = ppshift;
    return (!b(sd, 9) && !b(sd, 10)) || (b(sd, 7) && b(sd, 10)) || (!b(sd, 8) && b(sd, 9)) || (!b(sd, 7) && b(sd, 8)) ||
           !b(dsel, 1) || b(tfad, 13) || b(tfad, 12) || b(tfad, 11);
}

uint16_t TX1Math::mux_out(int dsel) const
{
    switch (dsel) {
    case 0: return muxlatch;
    case 1: return au_word(datarom_addr());
    case 2: return rol16(muxlatch, 4);
    default: return rol16(swap16(muxlatch), 3);
    }
}

void TX1Math::update_state()
{
    for (;;) {
        const uint16_t p = prom(promaddr);
        bool go = false;
        if (!go_en(inslatch) && go_en(p)) go = true;
        else if (go_en(inslatch) && go_en(p) && lhien(inslatch) && lloen(p)) go = true;
        inslatch = p & 0x7fff;
        mux = (inslatch >> 3) & 7;
        if (mux == T_INSCL) i0ff = 0;
        if (go) {
            const int ins = ins_with_i0();
            if (mux == T_DSELOE) {
                int dsel = (inslatch >> 8) & DSEL;
                dsel = (dsel & 2) | ((dsel & o4()) ^ 1);
                uint16_t data = mux_out(dsel);
                sn.kick(data, ins);
            } else if (lhien(inslatch) || lloen(inslatch)) {
                uint16_t data = 0;
                sn.kick(data, ins);
                if (lhien(inslatch) && lloen(inslatch)) muxlatch = data;
                else if (mux == T_LMSEL) {
                    if (lloen(inslatch)) muxlatch = uint16_t((muxlatch & 0x001f) | (data & 0xffe0));
                    else muxlatch = uint16_t((muxlatch & 0xffe0) | (data & 0x001f));
                } else {
                    const int o = o4();
                    if (lloen(inslatch)) {
                        muxlatch = uint16_t((muxlatch & 0x0fff) | (data & 0xf000));
                        if (!o) muxlatch = uint16_t((muxlatch & 0xf01f) | (data & 0x0fe0));
                    } else {
                        muxlatch = uint16_t((muxlatch & 0xffe0) | (data & 0x001f));
                        if (o) muxlatch = uint16_t((muxlatch & 0xf01f) | (data & 0x0fe0));
                    }
                }
            } else if (mux == T_PPSEN) {
                sn.kick(ppshift, ins);
            } else {
                uint16_t data = 0xffff;
                sn.kick(data, ins);
            }
        }
        if (p & 0x8000) break;
        inc_prom();
    }
}

void TX1Math::ps_shift(uint16_t value)
{
    uint16_t v = ppshift;
    if (value & 0x3800) {
        int shift = (value >> 11) & 7;
        while (shift) { v = uint16_t(v >> 1); shift >>= 1; }
    } else {
        int shift = reverse_nibble((value >> 7) & 0xf) >> 1;
        while (shift) { v = uint16_t(v << 1); shift >>= 1; }
    }
    ppshift = v;
}

uint16_t TX1Math::math_r(uint32_t offset)
{
    if (offset < 0x400) {
        const int ins = (offset & 0x200) ? ins_with_i0() : int((offset >> 1) & 7);
        sn.kick(retval, ins);
    } else if (offset < 0x800) {
        retval = 0xffff;
    } else if ((offset & 0xc00) == 0xc00) {
        int dsel = (inslatch >> 8) & DSEL;
        const int o = (mux == T_LMSEL) ? 0 : o4();
        dsel = (dsel & 2) | ((dsel & o) ^ 1);
        retval = mux_out(dsel);
        if (offset < 0xe00) {
            if (mux == T_PPSEN) ppshift = retval & 0x3fff;
            else if (mux == T_PSSEN) ppshift = retval;
            if (mux != T_ILDEN) { inc_prom(); update_state(); return retval; }
        }
    } else {
        retval = (mux == T_PPSEN) ? uint16_t(ppshift & 0x3fff) : 0xffff;
    }
    if (offset & INSLD) { promaddr = uint16_t((offset << 2) & 0x1ff); update_state(); }
    else if (offset & CNTST) { inc_prom(); update_state(); }
    return retval;
}

void TX1Math::math_w(uint32_t offset, uint16_t data)
{
    cpulatch = data;
    if (offset < 0x400) {
        const int ins = (offset & 0x200) ? ins_with_i0() : int((offset >> 1) & 7);
        sn.kick(cpulatch, ins);
    } else if ((offset & 0xc00) == 0x400) {
        ppshift = cpulatch & 0x3fff;
    } else if ((offset & 0xc00) == 0x800) {
        ps_shift(cpulatch);
    } else {
        muxlatch = cpulatch;
    }
    if (offset & INSLD) { promaddr = uint16_t((offset << 2) & 0x1ff); update_state(); }
    else if (offset & CNTST) { inc_prom(); update_state(); }
}

void TX1Math::latch_input(uint16_t value)
{
    cpulatch = value;
    if (mux == T_ILDEN) i0ff = (cpulatch & (1 << 14)) ? 1 : 0;
    else if (mux == T_MULEN) sn.kick(cpulatch, ins_with_i0());
    else if (mux == T_PPSEN) ppshift = cpulatch;
    else if (mux == T_PSSEN) { ps_shift(cpulatch); ppshift &= 0x7ff; }
    if (mux != T_ILDEN) { inc_prom(); update_state(); }
}

uint16_t TX1Math::spcs_rom_r(uint32_t offset)
{
    const uint32_t a = 0xfd000 + (offset & 0x3ffe);
    latch_input(uint16_t((*rom_)[a] | ((*rom_)[a + 1] << 8)));
    return cpulatch;
}

uint16_t TX1Math::spcs_ram_r(uint32_t offset)
{
    latch_input(ram_[(offset >> 1) & 0x3ff]);
    return cpulatch;
}

void TX1Math::save(StateWriter& w) const
{
    w.put(sn);
    w.put(cpulatch); w.put(promaddr); w.put(inslatch); w.put(mux); w.put(ppshift); w.put(i0ff); w.put(retval); w.put(muxlatch);
}

void TX1Math::load(StateReader& r)
{
    r.get(sn);
    r.get(cpulatch); r.get(promaddr); r.get(inslatch); r.get(mux); r.get(ppshift); r.get(i0ff); r.get(retval); r.get(muxlatch);
}

} // namespace vp::tatsumi
