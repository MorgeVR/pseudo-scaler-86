#include <algorithm>
#include <vector>
#include <cstdint>
#include "machines/tatsumi/bb_video.h"

#include <cstring>

#include "video/image.h"

namespace vp::tatsumi {

namespace {
inline uint32_t bit(uint32_t v, int b) { return (v >> b) & 1; }
inline uint8_t reverse8(uint8_t v)
{
    v = uint8_t(((v & 0xf0) >> 4) | ((v & 0x0f) << 4));
    v = uint8_t(((v & 0xcc) >> 2) | ((v & 0x33) << 2));
    v = uint8_t(((v & 0xaa) >> 1) | ((v & 0x55) << 1));
    return v;
}
// road flag register bits
constexpr int RD_WAVE1 = 7, RD_WAVE0 = 6, RD_TNLMD1 = 5, RD_TNLMD0 = 4, RD_TNLF = 3, RD_LINF = 2, RD_RVA7 = 1, RD_WANGL = 0;
} // namespace

void BBVideo::attach(const Regions& r)
{
    g_ = r;
    // Palette: three 4-bit resistor DACs (220R/470R/1K/2K2) plus a shared
    // 4K7 brightness bit per gun from a fourth PROM.
    const uint8_t* p = g_.proms->data();
    for (int i = 0; i < 256; ++i) {
        auto gun = [&](int base, int ibit) {
            const uint8_t v = p[i + base];
            return 0x06 * bit(p[i + 0x300], ibit) + 0x0d * bit(v, 0) + 0x1e * bit(v, 1) + 0x41 * bit(v, 2) + 0x8a * bit(v, 3);
        };
        pal_[i] = rgba(uint8_t(gun(0x000, 2)), uint8_t(gun(0x100, 1)), uint8_t(gun(0x200, 0)));
        chr_col_[i] = uint8_t(((i & 0xc0) >> 2) + p[0x400 + i]);
    }
}

void BBVideo::reset()
{
    r_ = Regs{};
    frame_sky_ = 0;
    std::fill(rod_.begin(), rod_.end(), 0);
}

// ---------------------------------------------------------------------------
// Registers
// ---------------------------------------------------------------------------
void BBVideo::gas_w(uint32_t offset, uint16_t data)
{
    // 2400-24ff road control: BASET0/1 bank accumulator, BSET, HASET/HSET
    // vertical accumulator, WASET wall counter, FLAGS.
    switch (offset & 0xe0) {
    case 0x00:
        r_.ba_inc = (r_.ba_inc & ~0x0000ffffu) | data;
        if (!(offset & 2)) r_.ba_val &= ~0x0000ffffu;
        break;
    case 0x20:
        data &= 0xff;
        r_.ba_inc = (r_.ba_inc & ~0xffff0000u) | (uint32_t(data) << 16);
        r_.bank_mode = data & 1;
        if (!(offset & 2)) r_.ba_val &= ~0xffff0000u;
        break;
    case 0x40:
        if (offset & 2) r_.ba_val = (r_.ba_inc + r_.ba_val) & 0x00ffffff;
        break;
    case 0x60:
        r_.h_inc = data;
        r_.shift = 0;
        if (!(offset & 2)) r_.h_val = 0;
        break;
    case 0x80:
        if (offset & 2) r_.h_val = uint16_t(r_.h_val + r_.h_inc);
        break;
    case 0xa0:
        r_.wa8 = uint8_t(data >> 8);
        r_.wa4 = 0;
        break;
    case 0xe0:
        r_.flags = uint8_t(data);
        break;
    }
    r_.gas = data; // latched by the LS373s
}

void BBVideo::slincs_w(int word, uint16_t data)
{
    if (word == 1) r_.slin_inc = uint8_t(data);
    else r_.slin_inc = r_.slin = 0;
}

void BBVideo::frame_update(const uint16_t* rcram)
{
    std::fill(rod_.begin(), rod_.end(), 0);
    if (junior_) draw_road_junior(rcram);
    else draw_road(rcram);
    frame_sky_ = r_.sky;
    // VSYNC: step the starting-line accumulator, clear the water LFSR
    r_.slin = uint8_t(r_.slin + r_.slin_inc);
    r_.wave_lfsr = 0;
}

// ---------------------------------------------------------------------------
// Characters (2bpp, 8x8, 128x32 map across the three screens)
// ---------------------------------------------------------------------------
void BBVideo::draw_chars(const uint16_t* vram, uint8_t* out) const
{
    const uint8_t* chars = g_.char_tiles->data();
    const uint8_t* gfx2 = chars + 0x4000;
    // the X/Y scroll word is the last word of character RAM
    const uint16_t sw = vram[junior_ ? 0x7ff : 0xfff];
    const uint32_t scroll_y = (sw >> 10) & 0x3f;
    const uint32_t x_mask = junior_ ? 0x1ff : 0x3ff;
    const uint32_t scroll_x = sw & x_mask;
    for (int y = 0; y < H; ++y) {
        uint32_t y_offs;
        if (y < 64) y_offs = uint32_t(y); // no vertical scrolling for the top band
        else {
            y_offs = (uint32_t(y) + (scroll_y | 0xc0) + 1) & 0xff;
            if (y_offs < 64) y_offs |= 0xc0;
        }
        uint32_t x_offs = (y_offs >= 64 && y_offs < 128) ? scroll_x : 0;
        const uint32_t y_gran = y_offs & 7;
        uint32_t d0 = 0, d1 = 0, colour = 0;
        auto fetch = [&] {
            const uint16_t v = junior_ ? vram[((y_offs << 3) & 0x7c0) + ((x_offs >> 3) & 0x3f)]
                                       : vram[((y_offs << 4) & 0xf80) + ((x_offs >> 3) & 0x7f)];
            const uint32_t tile = (v & 0x03ff) | ((v & 0x8000) >> 5);
            colour = (v & 0xfc00) >> 8;
            d0 = gfx2[(tile << 3) + y_gran];
            d1 = chars[(tile << 3) + y_gran];
        };
        if (x_offs & 7) fetch();
        uint8_t* o = out + size_t(y) * size_t(w_);
        for (int x = 0; x < w_; ++x) {
            const uint32_t xg = x_offs & 7;
            if (!xg) fetch();
            o[x] = uint8_t(colour | (((d1 >> (7 ^ xg)) & 1) << 1) | ((d0 >> (7 ^ xg)) & 1));
            x_offs = (x_offs + 1) & x_mask;
        }
    }
}

// ---------------------------------------------------------------------------
// Road
// ---------------------------------------------------------------------------
void BBVideo::road_pixels(int screen, int ls161, uint8_t rva0_6, uint8_t sld, uint32_t& rorev, uint8_t& rc0, uint8_t& rc1,
                          uint8_t& rc2, uint8_t& rc3) const
{
    const uint8_t* rom = g_.road->data();
    const uint8_t* prom0 = rom + 0x4000;
    const uint8_t* prom1 = rom + 0x4200;
    const uint8_t* prom2 = rom + 0x4400;
    // counter bits 10-7 plus 128 + 256 per screen select the strip
    const uint32_t s = uint32_t(ls161 & 0x780) + 128 + 256u * uint32_t(screen);
    const uint32_t carry = s & 0x800;
    const uint32_t rom_flip = (s & 0x200) ? 0 : 1;
    const uint32_t rom_en = !(s & 0x400) && !(carry ^ uint32_t(ls161 & 0x800));
    uint8_t d0 = 0, d1 = 0;
    rorev = !((rom_en && rom_flip) || (!rom_en && (ls161 & 0x4000)));
    if (rom_en) {
        uint32_t rha = (s & 0x180) | uint32_t(ls161 & 0x78);
        if (rom_flip) rha ^= 0x1f8;
        uint8_t d = rom[(1u << 13) | (rha << 4) | rva0_6];          // road chunk
        const uint32_t pa = (rom_flip ? 0x80u : 0u) | (d & 0x7fu);
        rc0 = prom0[pa]; rc1 = prom1[pa]; rc2 = prom2[pa];
        d = rom[(rha << 4) | rva0_6];                                 // dirt chunk
        d0 = prom0[0x100 | d];
        d1 = prom1[0x100 | d];
    } else {
        rc0 = rc1 = rc2 = rc3 = 0;
    }
    if (bit(sld, 4)) {
        if (bit(sld, 5)) d1 = uint8_t(~d1);
        rc3 = uint8_t(d0 & d1);
        if (rom_flip) rc3 = reverse8(rc3);
    } else {
        rc3 = 0;
    }
}

void BBVideo::draw_road(const uint16_t* rcram)
{
    const uint8_t* rcols = g_.proms->data() + 0x1500;
    const uint8_t* vprom = g_.road->data() + 0x4600;
    Regs& v = r_;

    const uint32_t tcmd = ((v.scol & 0xc000) >> 12) | ((v.scol & 0x00c0) >> 6);
    const uint32_t tnlmd0 = bit(v.flags, RD_TNLMD0), tnlmd1 = bit(v.flags, RD_TNLMD1);
    const uint32_t linf = bit(v.flags, RD_LINF), tnlf = bit(v.flags, RD_TNLF), wangl = bit(v.flags, RD_WANGL);
    const uint32_t wave0 = bit(v.flags, RD_WAVE0), wave1 = bit(v.flags, RD_WAVE1);
    const uint32_t rva_offs = bit(v.flags, RD_RVA7) ? 0x800 : 0xc00; // byte offset of the active road list
    auto ram = [&](uint32_t byte_off) -> uint16_t { return rcram[(byte_off >> 1) & 0x7ff]; };

    for (uint32_t y = 0; y < uint32_t(H); ++y) {
        const uint32_t rva8 = (v.h_val & 0x8000) || !(v.shift & 0x80);
        const uint8_t rva0_6 = uint8_t((v.h_val >> 7) & 0x7f);       // road row from the vertical accumulator
        const uint32_t rva20_6 = ((rva0_6 >> 3) & 0xe) | ((rva0_6 & 2) >> 1);
        const uint8_t ram_addr = uint8_t((~rva0_6 & 0x7f) << 1);       // RVA is inverted
        const uint16_t rcrdb = ram(rva_offs + ram_addr);
        const uint16_t rcrs10 = (rcrdb & 0xfc00) ? 0x0400 : 0;
        const uint16_t ls156a = ((rcrdb & 0xfc00) == 0xfc00) ? 0x800 : 0;
        int ls161 = ((rcrdb & 0x8000) >> 1) | ls156a | rcrs10 | (rcrdb & 0x03ff);
        const uint8_t sld = uint8_t((vprom[rva0_6] + v.slin) & 0x38);

        // vertical position comparators (starting line, water, tunnels...)
        uint32_t vp[8];
        for (int i = 1; i <= 7; ++i) vp[i] = ram(rva_offs + 0x1e0 + 2u * uint32_t(i)) >= y ? 0 : 1;
        const uint32_t vp1 = vp[1], vp2 = vp[2], vp3 = vp[3], vp4 = vp[4], vp5 = vp[5], vp6 = vp[6], vp7 = vp[7];

        const uint32_t rm0 = vp7 ? bit(v.scol, 4) : bit(v.scol, 12);
        const uint32_t rm1 = vp7 ? bit(v.scol, 5) : bit(v.scol, 13);
        const uint32_t rcmd = (vp7 ? v.scol : (v.scol >> 8)) & 0xf;      // wall / tunnel control

        // four horizontal position counters (walls and tunnels)
        uint32_t hp[4], hps0[4], hps1[4], hps2[4], hp_cy[4] = {0, 0, 0, 0};
        for (int n = 0; n < 4; ++n) {
            const uint16_t rv = ram(rva_offs + 0x1f8 + 2u * uint32_t(n));
            const uint32_t rs10 = (rv & 0xfc00) ? 0x0400 : 0;
            uint32_t h = v.wa8 + ((bit(rv, 15) << 11) | rs10 | (rv & 0x03ff));
            hp[n] = h & 0xff;
            h >>= 8;
            hps0[n] = (bit(h, 0) || bit(h, 2)) && !bit(h, 3);
            hps1[n] = (bit(h, 1) || bit(h, 2)) && !bit(h, 3);
            hps2[n] = bit(h, 2);
        }

        uint32_t bank_cnt = (v.ba_val >> 5) & 0x3ff;
        uint8_t rc0[3] = {0, 0, 0}, rc1[3] = {0, 0, 0}, rc2[3] = {0, 0, 0}, rc3[3] = {0, 0, 0};
        uint32_t rorev[3] = {0, 0, 0};
        if (ls161 & 7)
            for (int s = 0; s < 3; ++s) road_pixels(s, ls161, rva0_6, sld, rorev[s], rc0[s], rc1[s], rc2[s], rc3[s]);

        const uint32_t ic96_term1 = !tnlf || (vp5 && vp6) || (!vp3 && vp6) || (!vp4 && vp5) || (!vp3 && !vp4);
        const uint32_t ic96_o17 = (vp3 && vp4) || tnlmd0 || tnlmd1 || !vp1 || !tnlf;
        const uint32_t ic97_o12 = (!vp1 && !vp2 && !vp6) || (!vp1 && !vp2 && vp7) || (vp4 && !vp6) || (vp4 && vp7);
        const uint32_t ic97_o13 = (!vp1 && !vp2 && !vp5) || (!vp1 && !vp2 && vp7) || (vp3 && !vp5) || (vp3 && vp7);
        const uint32_t ic79_p19 = !(!(vp5 || vp6) || vp7) && !(tnlmd0 || tnlmd1);
        const uint32_t p7_line = (!vp5 && !vp6) || vp7 || !linf;

        uint8_t* row = rod_.data() + size_t(y) * W;
        for (int x = 0; x < SCREEN_W; ++x) {
            const uint32_t lfsr = v.wave_lfsr;
            const uint32_t wave = (wave0 ^ bit(lfsr, 0)) && (wave1 ^ bit(lfsr, 3)) && bit(lfsr, 5) && !bit(lfsr, 15) &&
                                  bit(lfsr, 11) && bit(lfsr, 13) && (rva20_6 < ((lfsr >> 8) & 0xf));
            const int pix = (ls161 & 7) ^ 7;
            const uint32_t hp0_en = !(hp_cy[0] || hps2[0]), hp1_en = !(hp_cy[1] || hps2[1]);
            const uint32_t hp2_en = !(hp_cy[2] || hps2[2]), hp3_en = !(hp_cy[3] || hps2[3]);
            const uint32_t hps00 = hps0[0], hps01 = hps1[0], hps10 = hps0[1], hps11 = hps1[1];
            const uint32_t hps20 = hps0[2], hps21 = hps1[2], hps30 = hps0[3], hps31 = hps1[3];

            if (!(ls161 & 7))
                for (int s = 0; s < 3; ++s) road_pixels(s, ls161, rva0_6, sld, rorev[s], rc0[s], rc1[s], rc2[s], rc3[s]);

            // road camber / banking
            uint32_t bnk[3];
            if (bit(v.ba_val, 23)) bnk[0] = bnk[1] = bnk[2] = 1;
            else if (v.ba_val & 0x007f8000) bnk[0] = bnk[1] = bnk[2] = 0;
            else { bnk[0] = bank_cnt < 0x400; bnk[1] = bank_cnt < 0x300; bnk[2] = bank_cnt < 0x200; }
            if (v.bank_mode) for (auto& b : bnk) b ^= 1;

            uint32_t px0[3], px1[3], px2[3], px3[3];
            for (int s = 0; s < 3; ++s) {
                px0[s] = bit(rc0[s], pix); px1[s] = bit(rc1[s], pix); px2[s] = bit(rc2[s], pix); px3[s] = bit(rc3[s], pix);
            }

            // wall / tunnel window terms, per screen (left, centre, right)
            uint32_t ic96[3], ic97[3];
            ic96[0] = ic96_term1 || (!hp1_en && hps10 && hps11 && vp6) || (!hp1_en && hps10 && hps11 && !vp4) ||
                      (!hp1_en && hps10 && hps11 && !hps20) || (!hp1_en && hps10 && hps11 && hp2_en) ||
                      (!hp1_en && hps10 && hps11 && !hps21) || (vp5 && !hps20) || (!vp3 && !hps20) || (vp5 && hp2_en) ||
                      (!vp3 && hp2_en) || (vp5 && !hps21) || (!vp3 && !hps21);
            ic96[1] = ic96_term1 || (hps10 && hps11 && vp4 && hp2_en && !hps20) || (!hp1_en && hps11 && vp4 && hp2_en && !hps20) ||
                      (hps10 && hps11 && vp6) || (!hp1_en && hps11 && vp6) || (hps10 && hps11 && vp4 && !hps21) ||
                      (!hp1_en && hps11 && vp4 && !hps21) || (vp5 && hp2_en && !hps20) || (!vp3 && hp2_en && !hps20) ||
                      (hps10 && hps11 && !vp4) || (!hp1_en && hps11 && !vp4) || (vp5 && !hps21) || (!vp3 && !hps21);
            ic96[2] = ic96_term1 || (!hp1_en && hps10 && vp4 && !hps20 && !hps21) || (!hp1_en && hps10 && vp4 && hp2_en && !hps21) ||
                      (!hp1_en && hps10 && vp4 && vp6) || (hps11 && vp4 && !hps20 && !hps21) || (hps11 && vp4 && hp2_en && !hps21) ||
                      (vp5 && !hps20 && !hps21) || (!vp3 && !hps20 && !hps21) || (vp5 && hp2_en && !hps21) ||
                      (!vp3 && hp2_en && !hps21) || (!hp1_en && hps10 && !vp4) || (hps11 && vp4 && vp6) || (hps11 && !vp4);
            const uint32_t t = (!vp1 && !vp2) || (vp2 && vp7);
            ic97[2] = t || (!hp0_en && hps00 && vp2 && !hps30 && !hps31) || (!hp0_en && hps00 && vp2 && hp3_en && !hps31) ||
                      (hps01 && vp2 && !hps30 && !hps31) || (hps01 && vp2 && hp3_en && !hps31);
            ic97[1] = t || (hps00 && hps01 && vp2 && hp3_en && !hps30) || (!hp0_en && hps01 && vp2 && hp3_en && !hps30) ||
                      (hps00 && hps01 && vp2 && !hps31) || (!hp0_en && hps01 && vp2 && !hps31);
            ic97[0] = t || (!hp0_en && hps00 && hps01 && vp2 && !hps30) || (!hp0_en && hps00 && hps01 && vp2 && hp3_en) ||
                      (!hp0_en && hps00 && hps01 && vp2 && !hps31);

            for (int s = 0; s < 3; ++s) {
                // tunnel / wall PAL (IC78 / IC80 / IC82)
                const uint32_t P4 = !(ic96[s] && ic96_o17 && ic97[s]);
                const uint32_t P6 = bit(sld, 3);
                const uint32_t P19 = wangl && bnk[s];
                const uint32_t o17 = (rorev[s] && !tnlmd1 && tnlmd0) || (!rorev[s] && tnlmd1 && !tnlmd0) ||
                                     (rorev[s] && ic97_o12) || (!rorev[s] && ic97_o13);
                const uint32_t o16 = p7_line || (px1[s] && !px0[s] && tnlmd1 && !tnlmd0) || (px2[s] && tnlmd1 && tnlmd0);
                const uint32_t o15 = !tnlf || (!P4 && px0[s] && P19) || (!P4 && px1[s] && P19) || (!P4 && o17) || (!P4 && px2[s]);
                const uint32_t o14 = !P6 || tnlmd0 || tnlmd1 || p7_line;
                // IC79
                const uint32_t ic79 = (!px2[s] && rorev[s] && o15) || (tnlf && !ic97[s]) || (tnlf && ic79_p19 && px2[s] && o15);

                // colour PAL (IC48 / IC50 / IC52)
                const uint32_t P5 = bit(tcmd, 3) ? p7_line : o16;
                const uint32_t P7 = bit(sld, 5), P8 = bit(sld, 4);
                const uint32_t o19 = (px2[s] && !rva8) || !bnk[s] || !P5 || !o15;
                uint8_t out = 0;
                if (o19) {
                    const uint32_t a0 = px0[s], a1 = px1[s], a2 = px2[s], a3 = px3[s];
                    const uint32_t o12 = o14 && ((a2 && a1 && a0 && rm1 && !rm0) || (!a2 && a1 && a0 && !P8 && rm0) ||
                                                 (a2 && a0 && !P7 && !rm1 && !rm0) || (a2 && !a1 && a0 && !P7 && !rm1) ||
                                                 (a2 && a1 && a0 && !P7 && !P8) || (a2 && a1 && a0 && !P8 && rm1) ||
                                                 (!a2 && !a3 && !rm0) || (!a1 && !a3 && rm1) || (!a2 && !a1 && !a3) || rva8 ||
                                                 (!a0 && !a3) || !o15 || !P5);
                    const uint32_t c16 = (a2 && P5 && rm1) || (P5 && rva8 && o15) || (!a0 && P5) || !o15;
                    const uint32_t c17 = (a0 && P5 && !rm0 && o15) || (!a1 && P5 && o15) || (P5 && rva8 && o15);
                    const uint32_t c18 = (!a2 && P5 && o15) || (P5 && rva8 && o15);
                    uint32_t ca;
                    if (vp6 || o16) {
                        ca = (!(o15 && P5)) ? ((tcmd & 7) | (o16 << 3)) : rcmd;
                        ca = (~ca & 0xf) << 4;
                    } else {
                        ca = 0xf0;
                    }
                    ca |= (ic79 << 3) | (c18 << 2) | (c17 << 1) | c16;
                    out = uint8_t(0x40 | ((!wave) << 5) | (o12 << 4) | (rcols[ca] & 0xf));
                }
                row[s * SCREEN_W + x] = out;
            }

            for (int n = 0; n < 4; ++n) {
                const uint32_t en = !(hp_cy[n] || hps2[n]);
                if (en) {
                    if ((hp[n] & 0xff) == 0xff) hp_cy[n] = 1;
                    else hp[n] = hp[n] + 1;
                }
            }
            v.wave_lfsr = uint16_t((v.wave_lfsr << 1) | (bit(v.wave_lfsr, 6) ^ !bit(v.wave_lfsr, 15)));
            bank_cnt = (bank_cnt + 1) & 0x7ff;
            ls161 = (ls161 + 1) & 0x7fff;
        }

        // wall angle counter
        if (wangl) { if (bit(v.flags, RD_TNLMD0)) --v.wa8; else ++v.wa8; }
        if (v.wa4 != 0xf) ++v.wa4;
        else {
            if (wangl) { if (bit(v.flags, RD_TNLMD0)) --v.wa8; else ++v.wa8; }
            v.wa4 = 1;
        }

        // vertical accumulator; the shift register switches the increment
        v.h_val = uint16_t(v.h_val + v.h_inc);
        const uint8_t sf = v.shift;
        if ((v.shift & 0x80) == 0) {
            v.shift = uint8_t(v.shift << 1);
            if ((sf & 0x08) == 0) v.shift |= uint8_t(bit(v.h_val, 15));
        }
        if ((sf & 0x08) && !(v.shift & 0x08)) v.h_inc = v.gas;

        v.ba_val = (v.ba_val + v.ba_inc) & 0x00ffffff;
    }
}

// Buggy Boy Junior: one screen, simplified PAL set (IC3/IC4/IC149-151).
void BBVideo::draw_road_junior(const uint16_t* rcram)
{
    const uint8_t* rcols = g_.proms->data() + 0x1500;
    const uint8_t* vprom = g_.road->data() + 0x4600;
    Regs& v = r_;
    const uint32_t tcmd = ((v.scol & 0xc000) >> 12) | ((v.scol & 0x00c0) >> 6);
    const uint32_t tnlmd0 = bit(v.flags, RD_TNLMD0), tnlmd1 = bit(v.flags, RD_TNLMD1);
    const uint32_t linf = bit(v.flags, RD_LINF), tnlf = bit(v.flags, RD_TNLF), wangl = bit(v.flags, RD_WANGL);
    const uint32_t wave0 = bit(v.flags, RD_WAVE0), wave1 = bit(v.flags, RD_WAVE1);
    const uint32_t rva_offs = bit(v.flags, RD_RVA7) ? 0x800 : 0xc00;
    auto ram = [&](uint32_t byte_off) -> uint16_t { return rcram[(byte_off >> 1) & 0x7ff]; };

    for (uint32_t y = 0; y < uint32_t(H); ++y) {
        const uint32_t rva8 = (v.h_val & 0x8000) || !(v.shift & 0x80);
        const uint8_t rva0_6 = uint8_t((v.h_val >> 7) & 0x7f);
        const uint32_t rva20_6 = ((rva0_6 >> 3) & 0xe) | ((rva0_6 & 2) >> 1);
        const uint8_t ram_addr = uint8_t((~rva0_6 & 0x7f) << 1);
        const uint16_t rcrdb = ram(rva_offs + ram_addr);
        const uint16_t rcrs10 = (rcrdb & 0xfc00) ? 0x0400 : 0;
        const uint16_t ls156a = ((rcrdb & 0xfc00) == 0xfc00) ? 0x800 : 0;
        int ls161 = ((rcrdb & 0x8000) >> 1) | ls156a | rcrs10 | (rcrdb & 0x03ff);
        const uint8_t sld = uint8_t((vprom[rva0_6] + v.slin) & 0x38);
        uint32_t vp[8];
        for (int i = 1; i <= 7; ++i) vp[i] = ram(rva_offs + 0x1e0 + 2u * uint32_t(i)) >= y ? 0 : 1;
        const uint32_t vp1 = vp[1], vp2 = vp[2], vp3 = vp[3], vp4 = vp[4], vp5 = vp[5], vp6 = vp[6], vp7 = vp[7];
        const uint32_t rm0 = vp7 ? bit(v.scol, 4) : bit(v.scol, 12);
        const uint32_t rm1 = vp7 ? bit(v.scol, 5) : bit(v.scol, 13);
        const uint32_t rcmd = (vp7 ? v.scol : (v.scol >> 8)) & 0xf;
        uint32_t hp[4], hps0[4], hps1[4], hps2[4], hp_cy[4] = {0, 0, 0, 0};
        for (int n = 0; n < 4; ++n) {
            const uint16_t rv = ram(rva_offs + 0x1f8 + 2u * uint32_t(n));
            const uint32_t rs10 = (rv & 0xfc00) ? 0x0400 : 0;
            uint32_t h = v.wa8 + ((bit(rv, 15) << 11) | rs10 | (rv & 0x03ff));
            hp[n] = h & 0xff;
            h >>= 8;
            hps0[n] = (bit(h, 0) || bit(h, 2)) && !bit(h, 3);
            hps1[n] = (bit(h, 1) || bit(h, 2)) && !bit(h, 3);
            hps2[n] = bit(h, 2);
        }
        const uint32_t ic4_o12 = (!vp1 && !vp2 && !vp6) || (!vp1 && !vp2 && vp7) || (vp4 && !vp6) || (vp4 && vp7);
        const uint32_t ic4_o13 = (!vp1 && !vp2 && !vp5) || (!vp1 && !vp2 && vp7) || (vp3 && !vp5) || (vp3 && vp7);
        const uint32_t ic149_o15 = (!vp5 && !vp6) || vp7 || !linf;
        const uint32_t ic151_o14 = !bit(sld, 3) || tnlmd0 || tnlmd1 || ic149_o15;
        uint32_t bank_cnt = (v.ba_val >> 5) & 0x3ff;
        uint8_t rc0 = 0, rc1 = 0, rc2 = 0, rc3 = 0;
        uint32_t rorev = 0;
        if (ls161 & 7) road_pixels(1, ls161, rva0_6, sld, rorev, rc0, rc1, rc2, rc3);

        uint8_t* row = rod_.data() + size_t(y) * size_t(w_);
        for (int x = 0; x < SCREEN_W; ++x) {
            const int pix = (ls161 & 7) ^ 7;
            const uint32_t hp0_en = !(hp_cy[0] || hps2[0]), hp1_en = !(hp_cy[1] || hps2[1]);
            const uint32_t hp2_en = !(hp_cy[2] || hps2[2]), hp3_en = !(hp_cy[3] || hps2[3]);
            (void)hp1_en;
            if (!(ls161 & 7)) road_pixels(1, ls161, rva0_6, sld, rorev, rc0, rc1, rc2, rc3);
            uint32_t bnkcs;
            if (v.bank_mode == 0) {
                if (bit(v.ba_val, 23)) bnkcs = 1;
                else if (v.ba_val & 0x007f8000) bnkcs = 0;
                else bnkcs = bank_cnt < 0x300;
            } else {
                if (bit(v.ba_val, 23)) bnkcs = 0;
                else if (v.ba_val & 0x007f8000) bnkcs = 1;
                else bnkcs = bank_cnt >= 0x300;
            }
            const uint32_t px0 = bit(rc0, pix), px1 = bit(rc1, pix), px2 = bit(rc2, pix), px3 = bit(rc3, pix);
            uint32_t ic4_o18;
            if (vp2)
                ic4_o18 = (hps0[0] && hps1[0] && hp3_en && !hps0[3]) || (!hp0_en && hps1[0] && hp3_en && !hps0[3]) ||
                          (hps0[0] && hps1[0] && !hps1[3]) || (!hp0_en && hps1[0] && !hps1[3]) || vp7;
            else
                ic4_o18 = !vp1;
            uint32_t ic3_o15;
            if (tnlf)
                ic3_o15 = (vp4 && !vp6 && !hp2_en && hps1[2]) || (vp4 && !vp6 && hps0[2] && hps1[2]) ||
                          (vp1 && !vp4 && !tnlmd1 && !tnlmd0) || (vp1 && !vp3 && !tnlmd1 && !tnlmd0) ||
                          ((!(hp_cy[1] || hps2[1])) && !hps0[1] && vp3 && !vp5) || (!hps1[1] && vp3 && !vp5);
            else
                ic3_o15 = !ic4_o18;
            const uint32_t ic151_o17 = (rorev && !tnlmd1 && tnlmd0) || (!rorev && tnlmd1 && !tnlmd0) || (rorev && ic4_o12) ||
                                       (!rorev && ic4_o13);
            const uint32_t ic151_o15 = !ic3_o15 ? ((px0 && bnkcs && wangl) || (px1 && bnkcs && wangl) || ic151_o17 || px2 || !tnlf)
                                                : !tnlf;
            const uint32_t ic151_o16 = (px1 && !px0 && tnlmd1 && !tnlmd0) || (px2 && tnlmd1 && tnlmd0) || ic149_o15;
            const uint32_t mux = bit(tcmd, 3) ? ic149_o15 : ic151_o16;
            const uint32_t ic150_o19 = (px2 && !rva8) || !bnkcs || !mux || !ic151_o15;
            uint8_t out = 0;
            if (ic150_o19) {
                const uint32_t ic149_o16 = (rorev && !px2 && ic151_o15) || (tnlf && vp5 && !vp7 && px2 && !tnlmd0 && !tnlmd1 && ic151_o15) ||
                                           (tnlf && vp6 && !vp7 && px2 && !tnlmd0 && !tnlmd1 && ic151_o15) || (tnlf && !ic4_o18);
                const uint32_t o16 = (px2 && mux && rm1) || (mux && rva8 && ic151_o15) || (!px0 && mux) || !ic151_o15;
                const uint32_t a = mux && ic151_o15;
                const uint32_t o17 = (a && !rm0 && px0) || (a && !px1) || (rva8 && a);
                const uint32_t o18 = (a && !px2) || (rva8 && a);
                const uint32_t sld5 = bit(sld, 5), sld4 = bit(sld, 4);
                uint32_t o12 = 0;
                if (ic151_o14)
                    o12 = rva8 || !mux || !ic151_o15 || (px2 && px1 && px0 && rm1 && !rm0) || (!px2 && px1 && px0 && !sld4 && rm0) ||
                          (px2 && px0 && !sld5 && !rm1 && !rm0) || (px2 && !px1 && px0 && !sld5 && !rm1) ||
                          (px2 && px1 && px0 && !sld5 && !sld4) || (px2 && px1 && px0 && !sld4 && rm1) || (!px2 && !px3 && !rm0) ||
                          (!px1 && !px3 && rm1) || (!px2 && !px1 && !px3) || (!px0 && !px3);
                uint32_t ca;
                if (vp6 || ic151_o16) {
                    ca = (!(ic151_o15 && mux)) ? ((tcmd & 7) | (ic151_o16 ? 8 : 0)) : rcmd;
                    ca = (~ca & 0xf) << 4;
                } else {
                    ca = 0xf0;
                }
                ca |= (ic149_o16 ? 8 : 0) | (o18 ? 4 : 0) | (o17 ? 2 : 0) | (o16 ? 1 : 0);
                const uint32_t lfsr = v.wave_lfsr;
                const uint32_t wave = (wave0 ^ bit(lfsr, 0)) && (wave1 ^ bit(lfsr, 3)) && bit(lfsr, 5) && !bit(lfsr, 15) &&
                                      bit(lfsr, 11) && bit(lfsr, 13) && (rva20_6 < ((lfsr >> 8) & 0xf));
                out = uint8_t(0x40 | (wave ? 0 : 0x20) | (o12 ? 0x10 : 0) | (rcols[ca] & 0xf));
            }
            row[x] = out;
            for (int n = 0; n < 4; ++n) {
                if (!(hp_cy[n] || hps2[n])) {
                    if ((hp[n] & 0xff) == 0xff) hp_cy[n] = 1;
                    else hp[n] = hp[n] + 1;
                }
            }
            v.wave_lfsr = uint16_t((v.wave_lfsr << 1) | (bit(v.wave_lfsr, 6) ^ !bit(v.wave_lfsr, 15)));
            bank_cnt = (bank_cnt + 1) & 0x7ff;
            ls161 = (ls161 + 1) & 0x7fff;
        }
        if (wangl) { if (bit(v.flags, RD_TNLMD0)) --v.wa8; else ++v.wa8; }
        if (v.wa4 != 0xf) ++v.wa4;
        else {
            if (wangl) { if (bit(v.flags, RD_TNLMD0)) --v.wa8; else ++v.wa8; }
            v.wa4 = 1;
        }
        v.h_val = uint16_t(v.h_val + v.h_inc);
        const uint8_t sf = v.shift;
        if ((v.shift & 0x80) == 0) {
            v.shift = uint8_t(v.shift << 1);
            if ((sf & 0x08) == 0) v.shift |= uint8_t(bit(v.h_val, 15));
        }
        if ((sf & 0x08) && !(v.shift & 0x08)) v.h_inc = v.gas;
        v.ba_val = (v.ba_val + v.ba_inc) & 0x00ffffff;
    }
}

// ---------------------------------------------------------------------------
// Objects
// ---------------------------------------------------------------------------
void BBVideo::list_objects(const uint16_t* objram, std::vector<BBObjInfo>& out) const
{
    const uint8_t* bug13 = g_.obj_luts->data();
    out.clear();
    for (int offs = 0; offs + 4 < 0x180; offs += 8) {
        if ((objram[offs] & 0xff00) == 0xff00) break;
        const int xs = objram[offs + 2] & 0xff;
        if (xs == 0) continue;
        BBObjInfo o{offs / 8, objram[offs] & 0xff, (objram[offs] >> 8) + 1, objram[offs + 4] & (junior_ ? 0x3ff : 0x7ff), xs,
                    objram[offs + 1], objram[offs + 3]};
        // same termination rules as the drawing loop
        uint16_t ys = o.y_scale;
        for (int y = o.y; y < H; ++y) {
            if (ys & 0x8000) break;
            if (bug13[(uint32_t(o.code) << 4) | ((ys >> 11) & 0xf)] == 0xff) break;
            o.bottom = y;
            ys = uint16_t(ys + o.y_step);
        }
        out.push_back(o);
    }
}

void BBVideo::draw_objects(const uint16_t* objram, BBObjSink& sink) const
{
    constexpr int FRAC = 16;
    const uint8_t* bug13 = g_.obj_luts->data();
    const uint8_t* bug18s = bug13 + 0x2000;
    const uint8_t* bb8 = g_.proms->data() + 0x1600;
    const uint8_t* bug16s = g_.obj_map->data();
    const uint8_t* bug17s = bug16s + 0x8000;
    const uint8_t* bb9o = g_.proms->data() + 0x500;
    const uint8_t* bb9e = bb9o + 0x800;
    const uint8_t* pixdata = g_.obj_tiles->data();
    const uint32_t x_mask = junior_ ? 0x3ff : 0x7ff;

    for (int offs = 0; offs + 4 < 0x180; offs += 8) {
        if ((objram[offs] & 0xff00) == 0xff00) break;          // end of list
        const uint32_t x_scale = objram[offs + 2] & 0xff;
        if (x_scale == 0) continue;
        uint16_t y_scale = objram[offs + 1];
        const uint16_t y_step = objram[offs + 3];
        const uint32_t code = objram[offs] & 0xff;
        const uint32_t attr = objram[offs + 2] >> 8;
        const uint32_t gxflip = (attr & 0x80) >> 7;
        uint32_t y = (objram[offs] >> 8) + 1;                   // +1 for the line buffer
        sink.begin_object({offs / 8, int(code), int(y), int(objram[offs + 4] & x_mask), int(x_scale), y_scale, y_step});

        for (; y < uint32_t(H); ++y) {
            if (y_scale & 0x8000) break;
            const uint32_t bug13_data = bug13[(code << 4) | ((y_scale >> 11) & 0xf)];
            if (bug13_data == 0xff) break;                       // bottom of the object
            uint32_t psa = (((code & 0x80) << 5) | ((code & 0x40) << 6)) & 0x1000;
            psa |= ((uint32_t(bb8[code]) << 8) | bug13_data) & 0x1fff;
            const uint32_t rom_addr = (psa & ~0xffu) << 2;
            const uint32_t x_step = (128u << FRAC) / x_scale;
            uint32_t x_acc = (psa & 0xff) << (FRAC + 5);
            uint32_t x = objram[offs + 4] & x_mask;
            bool newtile = true, lasttile = false;
            uint32_t dataend = 0, xflip = 0, opcd = 0;
            uint8_t data1 = 0, data2 = 0;
            for (;;) {
                if (newtile) {
                    const uint32_t low = (x_acc >> (FRAC + 3)) & x_mask;
                    uint32_t a2;
                    if (gxflip) {
                        // objects are grouped by width (16, 8 or 4 tiles)
                        uint32_t xm;
                        if (bit(psa, 11) || !bit(psa, 12)) xm = 0xf;
                        else if (!bit(psa, 9)) xm = 0x7;
                        else xm = 0x3;
                        a2 = rom_addr + (low ^ xm);
                    } else {
                        a2 = rom_addr + low;
                    }
                    const uint8_t d17 = bug17s[a2 & 0x7fff];
                    if ((d17 & 0x40) && dataend) lasttile = true;
                    dataend |= d17 & 0x40;
                    const uint8_t d16 = bug16s[a2 & 0x7fff];
                    const uint32_t psbb = (uint32_t(d17) << 8) | d16;
                    const uint32_t psbb67 = (bit(psbb, 12) ? psbb : (attr << 6)) & 0xc0;
                    const uint32_t pscb = ((((psbb & ~0xc0u) | psbb67) << 3) | ((y_scale >> 8) & 7)) & 0x7fff;
                    const uint32_t bank = ((bit(attr, 4) << 1) | bit(psbb, 13)) & 3;
                    const uint8_t* romp = pixdata + bank * 0x10000;
                    data1 = romp[pscb];
                    data2 = romp[pscb + 0x8000];
                    xflip = gxflip ^ !bit(psbb, 15);
                    const uint32_t d18 = bug18s[(bit(attr, 4) << 13) | (bit(psbb, 13) << 12) | (psbb & ~0xf0c0u) | psbb67];
                    const uint32_t opcd10_11 = ((attr << 8) & 0xc00) ^ 0xc00; // bits 11-10 inverted
                    const uint32_t opcd8_9 = (attr & 0x60) << 3;
                    opcd = (opcd10_11 | opcd8_9 | d18) & 0xfff;
                    newtile = false;
                }
                if (x < uint32_t(w_)) {
                    uint32_t b = (x_acc >> FRAC) & 7;
                    if (xflip) b ^= 7;
                    const uint32_t pix = (((data1 >> b) & 1) << 1) | ((data2 >> b) & 1);
                    if ((opcd & 0x80) || pix) {
                        const uint32_t a = ((opcd << 1) & 0x600) | ((opcd & 0x7f) << 2) | pix;
                        uint32_t colour = (opcd >> 6) & 0x30;
                        colour = ~(colour | ((x & 1) ? bb9o[a] : bb9e[a])) & 0x3f; // inverted on the schematic
                        sink.pixel(int(x), int(y), uint8_t(0x40 | colour));
                    }
                }
                if ((((x_acc + x_step) >> (FRAC + 3)) & x_mask) != ((x_acc >> (FRAC + 3)) & x_mask)) {
                    if (lasttile) break;
                    newtile = true;
                }
                x = (x + 1) & x_mask;
                x_acc += x_step;
            }
            y_scale = uint16_t(y_scale + y_step);
        }
    }
}

// ---------------------------------------------------------------------------
// Mixer
// ---------------------------------------------------------------------------
uint8_t BBVideo::combine(uint8_t chr, uint8_t rod, uint8_t obj, int y, uint8_t sky) const
{
    const uint8_t* chr_pal = g_.proms->data() + 0x400;
    const uint32_t sky_en = bit(sky, 7);
    const uint32_t sky_val = (((sky & 0x7fu) + uint32_t(y)) >> 2) & 0x3f;
    const uint32_t obj6 = bit(obj, 6), rod6 = bit(rod, 6);
    const uint32_t c = !(bit(chr, 7) && (chr & 3));
    uint32_t sel = ((obj6 && c) || (sky_en && !(chr & 3) && !obj6 && !rod6)) ? 0 : 1;
    sel |= (!(obj6 || rod6) || !c) ? 2 : 0;
    uint32_t out;
    if (sel == 0) out = obj & 0x3f;
    else if (sel == 1) out = rod & 0x3f;
    else if (sel == 2) out = sky_val;
    else out = ((chr & 0xc0) >> 2) + chr_pal[chr];
    return uint8_t((sel << 6) + out);
}

void BBVideo::combine_row(const uint8_t* chr, const uint8_t* rod, const uint8_t* obj, int n, int y, uint8_t sky,
                          uint32_t* out) const
{
    const bool sky_en = (sky & 0x80) != 0;
    const uint32_t sky_px = pal_[0x80 | ((((sky & 0x7fu) + uint32_t(y)) >> 2) & 0x3f)];
    for (int i = 0; i < n; ++i) {
        const uint8_t c = chr[i], r = rod[i], o = obj[i];
        const bool obj6 = (o & 0x40) != 0, rod6 = (r & 0x40) != 0;
        const bool cc = !((c & 0x80) && (c & 3));
        const uint32_t sel = (((obj6 && cc) || (sky_en && !(c & 3) && !obj6 && !rod6)) ? 0u : 1u) |
                             ((!(obj6 || rod6) || !cc) ? 2u : 0u);
        switch (sel) {
        case 0: out[i] = pal_[o & 0x3f]; break;
        case 1: out[i] = pal_[0x40 | (r & 0x3f)]; break;
        case 2: out[i] = sky_px; break;
        default: out[i] = pal_[(0xc0 + chr_col_[c]) & 0xff]; break;
        }
    }
}

void BBVideo::save(StateWriter& w) const
{
    w.put(r_);
    w.put(frame_sky_);
    w.blob(rod_);
}

void BBVideo::load(StateReader& r)
{
    r.get(r_);
    r.get(frame_sky_);
    std::vector<uint8_t> rod;
    r.blob(rod);
    if (r.ok && rod.size() == rod_.size()) rod_ = rod;
}

} // namespace vp::tatsumi
