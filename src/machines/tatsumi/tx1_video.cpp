#include <vector>
#include <cstdint>
#include "machines/tatsumi/tx1_video.h"

#include <algorithm>

#include "video/image.h"

namespace vp::tatsumi {

namespace {
inline uint32_t bit(uint32_t v, int b) { return (v >> b) & 1; }
constexpr int RD_RVA7 = 2, RD_TNLF = 3, RD_STLF = 4, RD_SCCHGF = 5;
} // namespace

void TX1Video::attach(const Regions& r)
{
    g_ = r;
    // 4-bit resistor DACs (2K2 / 1K / 470R / 220R) per gun, centre PROM set
    const double w[4] = {1.0 / 2200, 1.0 / 1000, 1.0 / 470, 1.0 / 220};
    const double tot = w[0] + w[1] + w[2] + w[3];
    auto dac = [&](uint8_t v) {
        double s = 0;
        for (int b = 0; b < 4; ++b) if (v & (1 << b)) s += w[b];
        return uint8_t(std::clamp(int(255.0 * s / tot + 0.5), 0, 255));
    };
    const uint8_t* p = g_.proms->data();
    for (int i = 0; i < 256; ++i) pal_[i] = rgba(dac(p[0x300 + i] & 0xf), dac(p[0x400 + i] & 0xf), dac(p[0x500 + i] & 0xf));
}

void TX1Video::reset()
{
    r_ = Regs{};
    frame_slock_ = false;
    std::fill(rod_.begin(), rod_.end(), 0);
}

void TX1Video::bankcs_w(uint32_t offset, uint16_t data)
{
    // address lines select BASET0 / BASET / BSET / HASET / HSET
    if (offset & 0x04) {
        r_.ba_inc = (r_.ba_inc & ~0x0000ffffu) | data;
        if (!(offset & 2)) r_.ba_val &= ~0x0000ffffu;
    }
    if (offset & 0x08) {
        data &= 0xff;
        r_.ba_inc = (r_.ba_inc & ~0xffff0000u) | (uint32_t(data) << 16);
        r_.bank_mode = bit(data, 1);
        if (!(offset & 2)) r_.ba_val &= ~0xffff0000u;
    }
    if (!(offset & 0x10)) {
        if (offset & 2) r_.ba_val = (r_.ba_inc + r_.ba_val) & 0x00ffffff;
    }
    if (offset & 0x20) {
        r_.h_inc = data;
        if (!(offset & 2)) r_.h_val = 0;
    }
    if (!(offset & 0x40)) r_.h_val = uint16_t(r_.h_val + r_.h_inc);
}

void TX1Video::slincs_w(int word, uint16_t data)
{
    if (word == 1) r_.slin_inc = uint8_t(data);
    else r_.slin_inc = r_.slin_val = 0;
}

void TX1Video::frame_update(const uint16_t* rcram)
{
    std::fill(rod_.begin(), rod_.end(), 0);
    draw_road(rcram);
    frame_slock_ = r_.slock != 0;
    r_.slin_val = uint8_t(r_.slin_val + r_.slin_inc); // VSYNC
}

void TX1Video::draw_chars(const uint16_t* vram, uint8_t* out) const
{
    const uint8_t* chars = g_.char_tiles->data();
    const uint8_t* gfx2 = chars + 0x4000;
    const uint32_t scroll_x = vram[0xfff] & 0x3ff;
    for (int y = 0; y < H; ++y) {
        const uint32_t y_offs = uint32_t(y);
        uint32_t x_offs = (y_offs >= 64 && y_offs < 128 && r_.slock) ? scroll_x : 0;
        const uint32_t y_gran = y_offs & 7;
        uint32_t d0 = 0, d1 = 0, colour = 0;
        auto fetch = [&] {
            const uint16_t v = vram[((y_offs << 4) & 0xf80) + ((x_offs >> 3) & 0x7f)];
            const uint32_t tile = (v & 0x03ff) | ((v & 0x8000) >> 5);
            colour = (v & 0xfc00) >> 8;
            d0 = gfx2[(tile << 3) + y_gran];
            d1 = chars[(tile << 3) + y_gran];
        };
        if (x_offs & 7) fetch();
        uint8_t* o = out + size_t(y) * W;
        for (int x = 0; x < W; ++x) {
            const uint32_t xg = x_offs & 7;
            if (!xg) fetch();
            o[x] = uint8_t(colour | (((d1 >> (7 ^ xg)) & 1) << 1) | ((d0 >> (7 ^ xg)) & 1));
            x_offs = (x_offs + 1) & 0x3ff;
        }
    }
}

// ---------------------------------------------------------------------------
// Road
// ---------------------------------------------------------------------------
namespace {
struct PixCtx {
    uint16_t scol;
};

uint8_t road_pixel(const PixCtx& c, const uint8_t apix[3], const uint8_t bpix[3], uint32_t pa, uint32_t pb, uint32_t stl,
                   uint32_t sld, uint32_t selb, uint32_t bnk, uint32_t rorev, uint32_t eb, uint32_t r, uint32_t delr)
{
    const uint32_t a0 = bit(apix[0], int(pa)), a1 = bit(apix[1], int(pa)), a2 = bit(apix[2], int(pa));
    const uint32_t b0 = bit(bpix[0], int(pb)), b1 = bit(bpix[1], int(pb)), b2 = bit(bpix[2], int(pb));
    const uint32_t c6 = bit(sld, 6), c5 = bit(sld, 5), c4 = bit(sld, 4), c3 = bit(sld, 2);
    const uint32_t sel = !bnk && ((a2 && !b0) || (!a0 && b2) || !a1 || !a2 || !b1 || !b2);
    const uint32_t d3 = (a2 && a1 && a0 && b2 && b1 && b0 && !rorev) || (a1 && b1 && !b0 && stl && !bnk && !c6) ||
                        (a1 && !a0 && b1 && stl && !bnk && !c6) || (a1 && !b2 && b1 && stl && !bnk && !c6) ||
                        (a2 && b2 && !b1 && stl && !bnk && !c4) || (a2 && !a1 && b2 && stl && !bnk && !c4) ||
                        (!a2 && a1 && b2 && stl && !bnk && !c6) || (a2 && !b2 && b1 && stl && !bnk && !c6) ||
                        (!a2 && !a1 && stl && !bnk && !c5) || (!b2 && !b1 && stl && !bnk && !c5) ||
                        (!b0 && !stl && !bnk && !c3) || (!b1 && !stl && !bnk && !c3) || (!a0 && !stl && !bnk && !c3) ||
                        (!a1 && !stl && !bnk && !c3) || (!a2 && !stl && !bnk && !c3) || (!b2 && !stl && !bnk && !c3) ||
                        (bnk && !rorev);
    uint32_t d2 = 0, d1 = 0, d0 = 0;
    if (eb == 0) {
        if (sel) {
            d2 = stl && (!a2 || !b2);
            d1 = !stl || (!a2 && !a1) || (!b1 && !b2) || (a2 && !b1) || (b2 && !a1);
            d0 = !stl || (!a2 && !a0 && b1) || (a1 && !b2 && !b0) || (!a2 && !a1 && !a0) || (!b2 && !b1 && !b0) ||
                 (a2 && a1 && !b0) || (!a0 && b2 && b1) || (a2 && !b1 && !b0) || (!a1 && !a0 && b2) ||
                 (!a2 && !a0 && b2) || (a2 && !b2 && !b0);
        } else {
            d2 = bit(c.scol, selb ? 2 : 10);
            d1 = bit(c.scol, selb ? 1 : 9);
            d0 = bit(c.scol, selb ? 0 : 8);
        }
    }
    return uint8_t((bnk << 6) | (r << 5) | ((!(sel && delr)) << 4) | (d3 << 3) | (d2 << 2) | (d1 << 1) | d0);
}
} // namespace

void TX1Video::draw_road(const uint16_t* rcram)
{
    const uint8_t* gfx3 = g_.gfx3->data();
    const uint8_t* rom_a = gfx3;
    const uint8_t* rom_b = gfx3 + 0x2000;
    const uint8_t* rom_c = gfx3 + 0x4000;
    const uint8_t* proms = g_.proms->data();
    const uint8_t* prom_a = proms + 0x1100;
    const uint8_t* prom_b = proms + 0x1300;
    const uint8_t* prom_c = proms + 0x1500;
    const uint8_t* vprom = proms + 0x1700;
    Regs& v = r_;
    const PixCtx ctx{v.scol};
    auto ram = [&](uint32_t i) { return rcram[i & 0x7ff]; };

    const uint32_t rva9_8 = (v.flags & 3u) << 8;
    const uint32_t rva7 = (!bit(v.flags, RD_RVA7)) << 7;
    const uint32_t tnlf = bit(v.flags, RD_TNLF), scchgf = bit(v.flags, RD_SCCHGF), stlf = bit(v.flags, RD_STLF);
    uint32_t vc = 0;
    uint8_t pix[2][4][3] = {};

    for (int y = 0; y < H; ++y) {
        const uint8_t rva6_0 = bit(v.h_val, 15) ? 0x7f : uint8_t((~v.h_val >> 7) & 0x7f);
        const uint32_t rva_addr = rva9_8 | rva6_0;
        const uint8_t sld = uint8_t(vprom[rva6_0] + v.slin_val);

        uint16_t rc = ram((0x80 + rva_addr) ^ 0x7ff);
        uint8_t r0_pcnt = rc & 7;
        uint16_t r0_hcnt = uint16_t((rc >> 3) & 0x7f);
        r0_hcnt |= (rc & 0xfc00) ? 0x80 : 0;
        r0_hcnt |= ((rc & 0xfc00) == 0xfc00) ? 0x100 : 0;
        rc = ram((rva7 + rva_addr) ^ 0x7ff);
        uint8_t r1_pcnt = rc & 7;
        uint16_t r1_hcnt = uint16_t((rc >> 3) & 0x7f);
        r1_hcnt |= (rc & 0xfc00) ? 0x80 : 0;
        r1_hcnt |= ((rc & 0xfc00) == 0xfc00) ? 0x100 : 0;
        r1_hcnt |= rc & 0x800;

        int feb[2][3] = {{0, 0, 0}, {0, 0, 0}}; // [road][screen] enables
        uint32_t rorev[3] = {0, 0, 0};
        auto get_pix = [&](int n, uint16_t hcnt) {
            const uint32_t addr = (uint32_t(rva6_0) << 5) | (hcnt & 0x1f);
            const uint8_t p1 = rom_a[addr], p2 = rom_b[addr], p3 = rom_c[addr];
            const uint8_t pa[4] = {p1, p2, p3, 0};
            for (int k = 0; k < 4; ++k) { pix[n][k][0] = prom_a[pa[k]]; pix[n][k][1] = prom_b[pa[k]]; pix[n][k][2] = prom_c[pa[k]]; }
        };
        auto load0 = [&] {
            get_pix(0, r0_hcnt);
            const int sc = (r0_hcnt >> 5) & 0xf;
            for (int s = 0; s < 3; ++s) feb[0][s] = (sc + s) & 0xc;
        };
        auto load1 = [&] {
            const uint32_t y4 = (r1_hcnt >> 4) & 1;
            uint32_t temp = (r1_hcnt >> 5) & 0xf;
            const uint32_t fl11 = bit(r1_hcnt, 15);
            get_pix(1, r1_hcnt);
            for (int s = 0; s < 3; ++s) {
                const uint32_t x = temp & 0xc;
                const uint32_t u = !(((temp & 1) && y4) || (temp & 2));
                rorev[s] = (fl11 && !x) || (fl11 && x && u);
                feb[1][s] = int(x);
                temp += 1;
            }
        };
        if (r0_pcnt & 7) load0();
        if (r1_pcnt & 7) load1();

        uint32_t bank_cnt = (v.ba_val >> 5) & 0x3ff;
        const uint16_t vat = ram((rva9_8 + 7) ^ 0x7f8);
        for (int k = 0; k < 5; ++k)
            if (y - 1 == int(ram((rva9_8 + 6 - uint32_t(k)) ^ 0x7f8))) ++vc;
        const uint32_t va8 = bit(vat, 8), va9 = bit(vat, 9), va10 = bit(vat, 10), va11 = bit(vat, 11);
        const uint32_t va12 = bit(vat, 12), va13 = bit(vat, 13), va14 = bit(vat, 14), va15 = bit(vat, 15);
        const uint32_t v0 = bit(vc, 0), v1 = bit(vc, 1), v2 = bit(vc, 2);
        uint8_t hc1_u = uint8_t(ram((rva9_8 + 1) ^ 0x7f8) >> 8), hc1_l = uint8_t(ram((rva9_8 + 1) ^ 0x7f8));
        uint8_t hc0_u = uint8_t(ram((rva9_8 + 0) ^ 0x7f8) >> 8), hc0_l = uint8_t(ram((rva9_8 + 0) ^ 0x7f8));

        const uint32_t stl = !stlf || v0 || (!v2 && !scchgf) || scchgf;
        const uint32_t selb = (!v2 && !scchgf) || v2;
        const uint32_t rltmp = (v2 && !v0 && !va10) || (!v2 && v0 && !va10) || (v2 && !v0 && !va11) || (v2 && !v1 && !v0) ||
                               (!v2 && v0 && !va11) || (!v2 && v1 && !v0) || (!v2 && !v1 && v0);
        const uint32_t rctmp = (v2 && !v0 && va9 && va8) || (!v2 && v0 && va9 && va8) || (v2 && !v0 && !va11) ||
                               (v2 && !v1 && !v0) || (!v2 && v0 && !va11) || (!v2 && v1 && !v0) || (!v2 && !v1 && v0);
        const uint32_t rrtmp = (v2 && !v0 && !va11 && !va10) || (!v2 && v0 && !va11 && !va10) || (v2 && !v0 && va9) ||
                               (!v2 && v0 && va9) || (v2 && !v1 && !v0) || (!v2 && v1 && !v0) || (!v2 && !v1 && v0);
        const uint32_t ectmp = (v2 && !v0 && va13 && va12) || (!v2 && v1 && va13 && va12) || (!v2 && !v1 && v0) ||
                               (v2 && !v0 && !va15) || (!v2 && v1 && !va15);
        const uint32_t eltmp = (v2 && !v0 && !va14) || (!v2 && v1 && !va14) || (!v2 && !v1 && v0) || (v2 && !v0 && !va15) ||
                               (!v2 && v1 && !va15);
        const uint32_t ertmp = (v2 && !v0 && !va15 && !va14) || (!v2 && v1 && !va15 && !va14) || (v2 && !v0 && va13) ||
                               (!v2 && v1 && va13) || (!v2 && !v1 && v0);
        const uint32_t tmpn = (v2 && !v0) || (!v2 && v0);
        const uint32_t tmpm = (v2 && !v0) || (!v2 && v1);
        const uint32_t tmpc = (!v1 && !v0) || v2;
        const uint32_t tmpd = v1 && v0 && va11;

        uint8_t* row = rod_.data() + size_t(y) * W;
        for (int x = 0; x < SCREEN_W; ++x) {
            const uint32_t pixnum0 = (r0_pcnt & 7) ^ 7, pixnum1 = (r1_pcnt & 7) ^ 7;
            const int sc0 = (r0_hcnt >> 5) & 0xf, sc1 = (r1_hcnt >> 5) & 0xf;
            if (!(r0_pcnt & 7)) load0();
            if (!(r1_pcnt & 7)) load1();

            uint32_t bnk[3];
            if (bit(v.ba_val, 23)) bnk[0] = bnk[1] = bnk[2] = 1;
            else if (v.ba_val & 0x007f8000) bnk[0] = bnk[1] = bnk[2] = 0;
            else { bnk[0] = bank_cnt < 0x400; bnk[1] = bank_cnt < 0x300; bnk[2] = bank_cnt < 0x200; }
            if (v.bank_mode) for (auto& b : bnk) b ^= 1;

            uint32_t cyu = hc1_u == 0xff, cyl = hc1_l == 0xff;
            const uint32_t rr[3] = {
                tnlf && (rltmp || (tmpn && (!cyl || (va8 && va9 && cyu)))),
                tnlf && (rctmp || (tmpn && ((!va10 && !cyl) || (va9 && cyu)))),
                tnlf && (rrtmp || (tmpn && ((!va11 && !cyl) || (va8 && cyu))))};
            const uint32_t del[3] = {
                !tnlf || tmpc || ((tmpd && va10) && ((!va8 && cyl) || (!va9 && cyl) || (!cyu && !cyl))),
                !tnlf || tmpc || (tmpd && ((!va8 && cyl && !cyu) || (!va8 && va10 && !cyu) || (!va9 && cyl) || (va10 && !va9))),
                !tnlf || tmpc || (v1 && v0 && va10 && !va9 && !va8 && cyl) || (v1 && v0 && va10 && !va9 && cyl && !cyu) ||
                    (tmpd && !va9 && !cyu) || (tmpd && !va9 && !va8)};
            cyu = hc0_u == 0xff; cyl = hc0_l == 0xff;
            const uint32_t eb[3] = {
                tnlf && (eltmp || (tmpm && (!cyl || (va12 && va13 && cyu)))),
                tnlf && (ectmp || (tmpm && ((!va14 && !cyl) || (va13 && cyu)))),
                tnlf && (ertmp || (tmpm && ((!va15 && !cyl) || (va12 && cyu))))};

            for (int s = 0; s < 3; ++s) {
                uint8_t out;
                if (!(bnk[s] && !rr[s])) {
                    const int a = feb[0][s] ? 3 : ((sc0 + s) & 3);
                    const int b = feb[1][s] ? 3 : ((sc1 + s) & 3);
                    out = road_pixel(ctx, pix[0][a], pix[1][b], pixnum0, pixnum1, stl, sld, selb, bnk[s], rorev[s], eb[s], rr[s], del[s]);
                } else {
                    out = uint8_t((bnk[s] << 6) | (rr[s] << 5));
                }
                row[s * SCREEN_W + x] = out;
            }

            if (!(++r0_pcnt & 7)) ++r0_hcnt;
            if (!(++r1_pcnt & 7)) ++r1_hcnt;
            if (hc0_u != 0xff) ++hc0_u;
            if (hc0_l != 0xff) ++hc0_l;
            if (hc1_u != 0xff) ++hc1_u;
            if (hc1_l != 0xff) ++hc1_l;
            bank_cnt = (bank_cnt + 1) & 0x7ff;
        }
        v.h_val = uint16_t(v.h_val + v.h_inc);
        v.ba_val = (v.ba_val + v.ba_inc) & 0x00ffffff;
    }
}

// ---------------------------------------------------------------------------
// Objects
// ---------------------------------------------------------------------------
void TX1Video::list_objects(const uint16_t* objram, std::vector<BBObjInfo>& out) const
{
    const uint8_t* ic48 = g_.user3->data();
    out.clear();
    for (int offs = 0; offs + 4 < 0x180; offs += 8) {
        if ((objram[offs] & 0xff00) == 0xff00) break;
        const int xs = objram[offs + 2] & 0xff;
        if (xs == 0) continue;
        BBObjInfo o{offs / 8, objram[offs] & 0xff, (objram[offs] >> 8) + 1, objram[offs + 4] & 0xfff, xs,
                    objram[offs + 1], objram[offs + 3]};
        uint16_t ys = o.y_scale;
        for (int y = o.y; y < H; ++y) {
            if (ys & 0x8000) break;
            if (ic48[(uint32_t(o.code) << 4) | ((ys >> 11) & 0xf)] == 0xff) break;
            o.bottom = y;
            ys = uint16_t(ys + o.y_step);
        }
        out.push_back(o);
    }
}

void TX1Video::draw_objects(const uint16_t* objram, BBObjSink& sink) const
{
    constexpr int FRAC = 16;
    constexpr uint32_t MASK = 0xfff;
    const uint8_t* ic48 = g_.user3->data();
    const uint8_t* ic281 = ic48 + 0x2000;
    const uint8_t* proms = g_.proms->data();
    const uint8_t* ic190 = proms + 0xc00;
    const uint8_t* ic162 = proms + 0xe00;
    const uint8_t* ic25 = proms + 0x1000;
    const uint8_t* ic106 = g_.obj_map->data();
    const uint8_t* ic73 = ic106 + 0x4000;
    const uint8_t* pixdata = g_.obj_tiles->data();

    for (int offs = 0; offs + 4 < 0x180; offs += 8) {
        if ((objram[offs] & 0xff00) == 0xff00) break;
        const uint32_t x_scale = objram[offs + 2] & 0xff;
        if (x_scale == 0) continue;
        uint16_t y_scale = objram[offs + 1];
        const uint16_t y_step = objram[offs + 3];
        const uint32_t code = objram[offs] & 0xff;
        const uint32_t attr = objram[offs + 2] >> 8;
        const uint32_t gxflip = (attr & 0x80) >> 7;
        uint32_t y = (objram[offs] >> 8) + 1;
        sink.begin_object({offs / 8, int(code), int(y), int(objram[offs + 4] & MASK), int(x_scale), y_scale, y_step});
        for (; y < uint32_t(H); ++y) {
            if (y_scale & 0x8000) break;
            const uint32_t ic48_data = ic48[(code << 4) | ((y_scale >> 11) & 0xf)];
            if (ic48_data == 0xff) break;
            const uint32_t psa = ((uint32_t(ic25[code]) << 8) | ic48_data) & 0xfff;
            const uint32_t rom_addr = (psa & ~0xffu) << 2;
            const uint32_t x_step = (128u << FRAC) / x_scale;
            uint32_t x_acc = (psa & 0xff) << (FRAC + 5);
            uint32_t x = objram[offs + 4] & MASK;
            bool newtile = true, lasttile = false;
            uint32_t dataend = 0, xflip = 0, opcd = 0;
            uint8_t data1 = 0, data2 = 0;
            for (;;) {
                if (newtile) {
                    const uint32_t low = (x_acc >> (FRAC + 3)) & MASK;
                    uint32_t a2;
                    if (gxflip) {
                        uint32_t xm;
                        if (bit(psa, 11) && bit(psa, 10)) xm = 0xf;
                        else if (bit(psa, 11) || bit(psa, 10) || bit(psa, 9)) xm = 0x7;
                        else xm = 0x3;
                        a2 = rom_addr + (xm ^ low);
                    } else {
                        a2 = rom_addr + low;
                    }
                    const uint8_t d106 = ic106[a2 & 0x3fff];
                    if ((d106 & 0x40) && dataend) lasttile = true;
                    dataend |= d106 & 0x40;
                    const uint8_t d73 = ic73[a2 & 0x7fff]; // may run past the 16 KB chip, as on MAME
                    const uint32_t lut = (uint32_t(d106) << 8) | d73;
                    const uint32_t psbb = lut & 0x1fff;
                    uint32_t pscb = psbb & 0xc3f;
                    if (bit(psbb, 12)) pscb |= psbb & 0x3c0;
                    else pscb |= (attr & 0xf) << 6;
                    if (bit(lut, 13)) pscb |= bit(psbb, 10) << 12;
                    else pscb |= (attr & 0x70) << 8;
                    pscb &= ~(1u << 12);
                    pscb |= bit(psbb, 10) << 12;
                    const uint32_t pscb11 = bit(pscb, 11);
                    const uint8_t* romp = pixdata + pscb11 * 0x8000;
                    const uint32_t grom = ((pscb << 3) | ((y_scale >> 8) & 7)) & 0x3fff;
                    data1 = romp[grom];
                    data2 = romp[grom + 0x4000];
                    xflip = gxflip ^ !bit(lut, 15);
                    const uint32_t a281 = (pscb & 0x3ff) | ((pscb & 0x7000) >> 2) | (pscb11 << 13);
                    opcd = ic281[a281];
                    newtile = false;
                }
                if (x < uint32_t(W)) {
                    uint32_t b = (x_acc >> FRAC) & 7;
                    if (xflip) b ^= 7;
                    const uint32_t pix = (((data1 >> b) & 1) << 1) | ((data2 >> b) & 1);
                    if ((opcd & 0x80) || pix) {
                        const uint32_t pa = ((opcd << 2) | pix) & 0x1ff;
                        const uint8_t colour = uint8_t(~((x & 1) ? ic190[pa] : ic162[pa]) & 0x3f);
                        sink.pixel(int(x), int(y), uint8_t(0x40 | colour));
                    }
                }
                if ((((x_acc + x_step) >> (FRAC + 3)) & MASK) != ((x_acc >> (FRAC + 3)) & MASK)) {
                    if (lasttile) break;
                    newtile = true;
                }
                x = (x + 1) & MASK;
                x_acc += x_step;
            }
            y_scale = uint16_t(y_scale + y_step);
        }
    }
}

uint8_t TX1Video::combine(uint8_t chr, uint8_t rod, uint8_t obj) const
{
    const uint8_t* chr_pal = g_.proms->data() + 0x900;
    const uint32_t c7 = bit(chr, 7), c1 = bit(chr, 1), c0 = bit(chr, 0);
    const uint32_t r6 = bit(rod, 6), r5 = bit(rod, 5), obj6 = bit(obj, 6);
    const uint32_t term1 = !(c7 && c1), term2 = !(c7 && c0), term3 = r5 || !r6;
    const uint32_t p12 = !(term1 && term2 && term3);
    const uint32_t p6 = !(obj6 && term1 && term2);
    const uint32_t sel = p12 | (p6 << 1);
    const uint32_t psel = ((!(p6 && p12)) << 1) | p6;
    uint32_t out;
    if (sel == 3) out = ((chr & 0xc0u) >> 2) | (chr_pal[chr] & 0xfu);
    else if (sel == 2) out = rod & 0x3fu;
    else out = obj & 0x3fu;
    return uint8_t((psel << 6) | out);
}

void TX1Video::combine_row(const uint8_t* chr, const uint8_t* rod, const uint8_t* obj, int n, uint32_t* out) const
{
    for (int i = 0; i < n; ++i) out[i] = pal_[combine(chr[i], rod[i], obj[i])];
}

void TX1Video::save(StateWriter& w) const
{
    w.put(r_);
    w.put(frame_slock_);
    w.blob(rod_);
}

void TX1Video::load(StateReader& r)
{
    r.get(r_);
    r.get(frame_slock_);
    std::vector<uint8_t> rod;
    r.blob(rod);
    if (r.ok && rod.size() == rod_.size()) rod_ = rod;
}

} // namespace vp::tatsumi
