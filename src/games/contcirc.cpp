#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/contcirc.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "video/road_feel.h"
#include "core/state.h"

namespace vp {

using taitoz::Mem16;

// ---------------------------------------------------------------------------
// ROM set: MAME 'contcirc' (World). Layout from MAME 0.139u1 taito_z.c.
// ---------------------------------------------------------------------------
static std::vector<RegionSpec> contcirc_regions()
{
    using L = LoadType;
    return {
        {"maincpu", 0x40000, {
            {"ic25", 0xf5c92e42, 0x20000, 0x00000, L::Even16},
            {"ic26", 0xe7c1d1fa, 0x20000, 0x00001, L::Even16}}},
        {"sub", 0x40000, {
            {"ic35", 0x16522f2d, 0x20000, 0x00000, L::Even16},
            {"cc_36.bin", 0xa1732ea5, 0x20000, 0x00001, L::Even16}}},
        {"audiocpu", 0x1c000, {
            {"b33-30.11", 0xd8746234, 0x04000, 0x00000, L::Bytes},
            {"b33-30.11", 0xd8746234, 0x0c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x80000, {{"b33-02.57", 0xf6fb3ba2, 0x80000, 0, L::Bytes}}},
        {"gfx2", 0x200000, {
            {"b33-06", 0x2cb40599, 0x80000, 0, L::Byte32},
            {"b33-05", 0xbddf9eea, 0x80000, 1, L::Byte32},
            {"b33-04", 0x8df866a2, 0x80000, 2, L::Byte32},
            {"b33-03", 0x4f6c36d9, 0x80000, 3, L::Byte32}}},
        {"gfx3", 0x80000, {{"b33-01.3", 0xf11f2be8, 0x80000, 0, L::Bytes}}},
        {"user1", 0x80000, {{"b33-07.64", 0x151e1f52, 0x80000, 0, L::Bytes}}},
        {"ymsnd", 0x100000, {
            {"b33-09.18", 0x1e6724b5, 0x80000, 0x00000, L::Bytes},
            {"b33-10.17", 0xe9ce03ab, 0x80000, 0x80000, L::Bytes}}},
        {"ymsnd.deltat", 0x80000, {{"b33-08.19", 0xcaa1c4c8, 0x80000, 0, L::Bytes}}},
    };
}

static const GfxLayout tile16x8_layout = {
    16, 8, 4,
    {0, 8, 16, 24},
    {32, 33, 34, 35, 36, 37, 38, 39, 0, 1, 2, 3, 4, 5, 6, 7},
    {0 * 64, 1 * 64, 2 * 64, 3 * 64, 4 * 64, 5 * 64, 6 * 64, 7 * 64},
    64 * 8};

static const GfxLayout charlayout = {
    8, 8, 4,
    {0, 1, 2, 3},
    {2 * 4, 3 * 4, 0 * 4, 1 * 4, 6 * 4, 7 * 4, 4 * 4, 5 * 4},
    {0 * 32, 1 * 32, 2 * 32, 3 * 32, 4 * 32, 5 * 32, 6 * 32, 7 * 32},
    32 * 8};

// Native screen: 320 x 224 visible, MAME bitmap rows 24-247.
static constexpr int SCREEN_W = 320, SCREEN_H = 224, FIRST_ROW = 24;
static constexpr int CPU_CLOCK = 12000000, FPS = 60, SLICES = 256;
static constexpr int SPRITE_Y_OFFS = 5;
// Depth. The player's car is drawn at full zoom (0x7f): it is the screen
// plane. Its wheels touch the road 123.2 lines below the horizon (measured:
// sprite content bottom vs. the road's horizon), so a sprite at zoom z is at
// inverse depth (z + 1) / 128 and stands 123.2 x that many lines down.
//
// Road: the road ROM (b33-01) holds the road pre-scaled for distance, one row
// per distance step: row g is 2g + 1 pixels wide (apex at -0.5), road B uses
// rows 512 + g of the same geometry. On flat ground rows advance 2.50 per
// line below the horizon, so the car's contact line is row 2.5 x 123.2 = 308.
static constexpr int CAR_ZOOMY = 0x7f;
static constexpr float CAR_LINES = 123.2f;
static constexpr float CAR_ROW = 2.5f * CAR_LINES;

// ---------------------------------------------------------------------------
// CPU A: 0x000000 ROM, 0x080000 RAM, 0x084000 shared, 0x090000 output port,
// 0x100000 palette, 0x200000 tilemaps, 0x300000 road, 0x400000 sprites
// ---------------------------------------------------------------------------
struct ContCirc::BusA : Bus {
    ContCirc& m;
    explicit BusA(ContCirc& g) : m(g) {}

    uint16_t read16(uint32_t a) override
    {
        if (a < 0x040000) return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        if (a >= 0x080000 && a < 0x084000) return m.ram_a_.r16(a - 0x080000);
        if (a >= 0x084000 && a < 0x088000) return m.shared_.r16(a - 0x084000);
        if (a >= 0x100000 && a < 0x100008) return (a & 6) == 2 ? m.pcr_.read_data() : 0xff;
        if (a >= 0x200000 && a < 0x210000) return m.scn_.ram.r16(a - 0x200000);
        if (a >= 0x220000 && a < 0x220010) return m.scn_.ctrl_r16(a - 0x220000);
        if (a >= 0x300000 && a < 0x302000) return m.rod_.ram.r16(a - 0x300000);
        if (a >= 0x400000 && a < 0x400700) return m.spriteram_.r16(a - 0x400000);
        return 0;
    }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = read16(a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override
    {
        if (a < 0x040000) return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        return read16(a);
    }
    void write16(uint32_t a, uint16_t v) override
    {
        if (a >= 0x080000 && a < 0x084000) { m.ram_a_.w16(a - 0x080000, v); return; }
        if (a >= 0x084000 && a < 0x088000) { m.shared_.w16(a - 0x084000, v); return; }
        if (a == 0x090000) { m.out_w(v); return; }
        if (a == 0x100000) { m.pcr_.write_addr(v); return; }
        if (a == 0x100002) { m.pcr_.write_data(v); return; }
        if (a >= 0x200000 && a < 0x210000) { m.scn_.ram.w16(a - 0x200000, v); return; }
        if (a >= 0x220000 && a < 0x220010) { m.scn_.ctrl_w16(a - 0x220000, v); return; }
        if (a >= 0x300000 && a < 0x302000) { m.rod_.ram.w16(a - 0x300000, v); return; }
        if (a >= 0x400000 && a < 0x400700) { m.spriteram_.w16(a - 0x400000, v); return; }
    }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a >= 0x080000 && a < 0x084000) { m.ram_a_.w8(a - 0x080000, v); return; }
        if (a >= 0x084000 && a < 0x088000) { m.shared_.w8(a - 0x084000, v); return; }
        if (a == 0x090001) { m.out_w(v); return; }
        if (a >= 0x100000 && a < 0x100004) {
            if ((a & ~1u) == 0x100000) m.pcr_.write_addr(v); else m.pcr_.write_data(v);
            return;
        }
        if (a >= 0x200000 && a < 0x210000) { m.scn_.ram.w8(a - 0x200000, v); return; }
        if (a >= 0x220000 && a < 0x220010) { m.scn_.ctrl_w8(a - 0x220000, v); return; }
        if (a >= 0x300000 && a < 0x302000) { m.rod_.ram.w8(a - 0x300000, v); return; }
        if (a >= 0x400000 && a < 0x400700) { m.spriteram_.w8(a - 0x400000, v); return; }
    }
};

// ---------------------------------------------------------------------------
// CPU B: 0x000000 ROM, 0x080000 RAM, 0x084000 shared, 0x100000 I/O, 0x200000 sound
// ---------------------------------------------------------------------------
struct ContCirc::BusB : Bus {
    ContCirc& m;
    explicit BusB(ContCirc& g) : m(g) {}

    uint16_t read16(uint32_t a) override
    {
        if (a < 0x040000) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        if (a >= 0x080000 && a < 0x084000) return m.ram_b_.r16(a - 0x080000);
        if (a >= 0x084000 && a < 0x088000) return m.shared_.r16(a - 0x084000);
        if (a == 0x100000) return m.ioc_.read_port_data();
        if (a == 0x100002) return m.ioc_.port;
        if (a == 0x200002) return m.syt_.master_comm_r();
        return 0;
    }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = read16(a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override
    {
        if (a < 0x040000) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        return read16(a);
    }
    void write16(uint32_t a, uint16_t v) override
    {
        if (a >= 0x080000 && a < 0x084000) { m.ram_b_.w16(a - 0x080000, v); return; }
        if (a >= 0x084000 && a < 0x088000) { m.shared_.w16(a - 0x084000, v); return; }
        if (a == 0x100000) { m.ioc_.write_port_data(uint8_t(v)); return; }
        if (a == 0x100002) { m.ioc_.port = uint8_t(v); return; }
        if (a == 0x200000) { m.syt_.master_port_w(uint8_t(v)); return; }
        if (a == 0x200002) { m.syt_.master_comm_w(uint8_t(v)); return; }
    }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a >= 0x080000 && a < 0x084000) { m.ram_b_.w8(a - 0x080000, v); return; }
        if (a >= 0x084000 && a < 0x088000) { m.shared_.w8(a - 0x084000, v); return; }
        if (a == 0x100001) { m.ioc_.write_port_data(v); return; }
        if (a == 0x100003) { m.ioc_.port = v; return; }
        if (a == 0x200001) { m.syt_.master_port_w(v); return; }
        if (a == 0x200003) { m.syt_.master_comm_w(v); return; }
    }
};

// ---------------------------------------------------------------------------

ContCirc::ContCirc()
{
    info_.id = "contcirc";
    info_.title = "Continental Circus (World)";
    info_.year = "1987";
    info_.maker = "Taito";
    info_.native_width = SCREEN_W;
    info_.native_height = SCREEN_H;
    info_.refresh = FPS;
}

ContCirc::~ContCirc() = default;

bool ContCirc::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    if (!roms_.build(contcirc_regions(), err)) return false;

    rom_a_ = roms_.region("maincpu");
    rom_b_ = roms_.region("sub");
    road_rom_ = roms_.region("gfx3");
    spritemap_ = roms_.region("user1");
    const auto& g1 = roms_.region("gfx1");
    const auto& g2 = roms_.region("gfx2");
    gfx_scr_ = decode_gfx(charlayout, g1.data(), g1.size());
    gfx_obj_ = decode_gfx(tile16x8_layout, g2.data(), g2.size());
    VP_INFO("contcirc: decoded %d SCR tiles, %d OBJ tiles", gfx_scr_.count, gfx_obj_.count);

    pcr_.rbswap = true;
    scn_.set_gfx(&gfx_scr_);
    rod_.set_gfx(&road_rom_);

    bus_a_ = std::make_unique<BusA>(*this);
    bus_b_ = std::make_unique<BusB>(*this);
    cpu_a_ = std::make_unique<M68000>(*bus_a_, "maincpu");
    cpu_b_ = std::make_unique<M68000>(*bus_b_, "sub");
    sound_.attach(&roms_.region("audiocpu"), &roms_.region("ymsnd"), &roms_.region("ymsnd.deltat"), &syt_);
    sound_.mono = true;      // front/rear cabinet mix (see TaitoSound::mono)
    sound_.fm_gain = 2.0f;   // MAME: contcirc routes the YM2610 at 2.0 (Chase H.Q. 1.0)

    road_params_.y_offs = -3;
    road_params_.type = 1;
    road_params_.road_trans = false;
    road_params_.low_priority = 1;
    road_params_.high_priority = 2;

    reset();
    return true;
}

void ContCirc::reset()
{
    ram_a_.clear(); shared_.clear(); ram_b_.clear(); spriteram_.clear();
    scn_.reset(); rod_.reset(); pcr_.reset(); syt_.reset();
    sound_.reset();
    ioc_ = taitoz::TaitoIOC{};
    out_ = 0;
    cpu_a_->reset();
    cpu_b_->reset();
}

void ContCirc::out_w(uint16_t v)
{
    out_ = v & 0xff;
    // bit 0: sound CPU reset (MAME 0.139: low = held in reset)
    sound_.set_reset_line(!(v & 1));
    // bits 4/5: 3D glasses shutter control (SCPSW / SCP); bits 6/7: road palette bank
}

void ContCirc::apply_inputs(const Inputs& in)
{
    auto& p = ioc_.port_in;
    uint8_t dswa = 0xff;                 // upright, demo sounds on, 1 coin 1 credit
    if (in.test) dswa &= ~0x04;
    p[0] = dswa;
    p[1] = dsw_b;

    uint8_t in0 = 0x13;                  // coins and pedals are active high
    if (in.coin1) in0 |= 0x08;
    if (in.coin2) in0 |= 0x04;
    if (in.service) in0 &= ~0x10;
    if (in.accel > 0.5f) in0 |= 0x80;
    p[2] = in0;

    uint8_t in1 = 0x0f;
    if (in.start1) in1 &= ~0x08;
    if (!in.gear_high) in1 |= 0x10;      // set = low gear (MAME: "holding b4 = lo gear")
    if (in.brake > 0.5f) in1 |= 0x80;
    p[3] = in1;
    p[7] = 0xff;

    // Steering through ports 8/9: signed, +0x60 full left, -0x60 full right.
    steer_ = int16_t(std::lround(-std::clamp(in.steer, -1.0f, 1.0f) * 0x60));
    p[8] = uint8_t(steer_ & 0xff);
    p[9] = uint8_t((steer_ >> 8) & 0xff);
}

void ContCirc::run_frame(const Inputs& in)
{
    apply_inputs(in);
    cpu_a_->set_irq(6);
    cpu_b_->set_irq(6);
    const int per_frame = CPU_CLOCK / FPS;
    const int z80_per_frame = taitoz::TaitoSound::Z80_CLOCK / FPS;
    int done = 0, zdone = 0;
    for (int s = 0; s < SLICES; ++s) {
        const int target = int((int64_t(per_frame) * (s + 1)) / SLICES);
        const int ztarget = int((int64_t(z80_per_frame) * (s + 1)) / SLICES);
        cpu_a_->run(target - done);
        cpu_b_->run(target - done);
        sound_.run(ztarget - zdone);
        done = target;
        zdone = ztarget;
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> ContCirc::save_state() const
{
    StateWriter w;
    w.tag("VPOINT-CONTCIRC-1");
    w.blob(cpu_a_->save());
    w.blob(cpu_b_->save());
    for (const Mem16* m : {&ram_a_, &shared_, &ram_b_, &spriteram_, &scn_.ram, &rod_.ram}) w.blob(m->b);
    w.bytes(scn_.ctrl, sizeof scn_.ctrl);
    pcr_.save(w);
    ioc_.save(w);
    syt_.save(w);
    w.put(out_);
    w.blob(sound_.save());
    return w.data;
}

bool ContCirc::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("VPOINT-CONTCIRC-1");
    if (!r.ok) return false;
    std::vector<uint8_t> a, b, snd;
    r.blob(a);
    r.blob(b);
    std::vector<std::vector<uint8_t>> mems(6);
    for (auto& m : mems) r.blob(m);
    if (!r.ok) return false;
    Mem16* dst[] = {&ram_a_, &shared_, &ram_b_, &spriteram_, &scn_.ram, &rod_.ram};
    for (int i = 0; i < 6; ++i) if (mems[size_t(i)].size() != dst[i]->b.size()) return false;
    r.bytes(scn_.ctrl, sizeof scn_.ctrl);
    pcr_.load(r);
    ioc_.load(r);
    syt_.load(r);
    r.get(out_);
    r.blob(snd);
    if (!r.ok || !cpu_a_->load(a) || !cpu_b_->load(b) || !sound_.load(snd)) return false;
    for (int i = 0; i < 6; ++i) dst[i]->b = mems[size_t(i)];
    return true;
}

// ---------------------------------------------------------------------------
// Debugging
// ---------------------------------------------------------------------------
void ContCirc::dump_sprites(FILE* f) const
{
    for (int i = 0; i < 0x700 / 8; ++i) {
        const uint16_t w0 = spriteram_.w(size_t(i) * 4), w1 = spriteram_.w(size_t(i) * 4 + 1);
        const uint16_t w2 = spriteram_.w(size_t(i) * 4 + 2), w3 = spriteram_.w(size_t(i) * 4 + 3);
        if (!(w1 & 0x7ff)) continue;
        const int zoomy = w0 >> 9;
        int y = (w0 & 0x1ff) + SPRITE_Y_OFFS + (128 - (zoomy + 1));
        int x = w2 & 0x1ff;
        if (x > 0x140) x -= 0x200;
        if (y > 0x140) y -= 0x200;
        std::fprintf(f, "  spr %3d tile %03x zx %02x zy %02x x %4d y %4d bottom %4d pri %d col %02x\n", i, w1 & 0x7ff, w3 & 0x7f,
                     zoomy, x, y - FIRST_ROW, y + zoomy + 1 - FIRST_ROW, w2 >> 15, w3 >> 8);
    }
}

void ContCirc::dump_road(FILE* f) const
{
    std::fprintf(f, "road ctrl %04x  out %02x\n", rod_.control(), out_);
    for (int line = 0; line < SCREEN_H; line += 4) {
        int ga, gb;
        rod_.line_gfx(line + FIRST_ROW, road_params_, ga, gb);
        float wa, wb;
        rod_.line_widths(line + FIRST_ROW, road_params_, wa, wb);
        float l = -1, r = -1;
        rod_.line_span(line + FIRST_ROW, road_params_, SCREEN_W, l, r);
        std::fprintf(f, "  line %3d  A gfx %4d width %6.1f | B gfx %4d width %6.1f | inv %.3f span %.0f..%.0f\n", line, ga, wa, gb, wb,
                     road_depth_.inv(0, line), l, r);
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
float ContCirc::road_inv_for_row(int g) const
{
    if (g < 0) return 0.0f;                         // no road on this line
    if (g >= 512) g -= 512;                         // road B: same geometry
    return (float(g) + 0.5f) / CAR_ROW;
}

void ContCirc::begin_render(const stereo::Settings&)
{
    road_params_.palette_offs = ((out_ & 0xc0) >> 6) << 6;
    road_depth_.begin(SCREEN_H);
    for (int line = 0; line < SCREEN_H; ++line) {
        int ga, gb;
        rod_.line_gfx(line + FIRST_ROW, road_params_, ga, gb);
        // road A, or road B where only B is drawn
        road_depth_.set_line_inv(0, line, road_inv_for_row(ga >= 0 ? ga : gb));
    }
    road_depth_.finish_direct();
    road_feel(SCREEN_H, SCREEN_W * 0.5f, float(SCREEN_W),
              [&](int line, float& l, float& r) { return rod_.line_span(line + FIRST_ROW, road_params_, SCREEN_W, l, r); },
              [&](int line) { return road_depth_.inv(0, line); }, fb_);
}

void ContCirc::draw_sprites(Canvas& c, const stereo::Eye& eye) const
{
    // MAME contcirc_draw_sprites_16x8: 8 x 16 chunks of 16x8 pixels per sprite
    static const uint32_t primasks[2] = {0xf0, 0xfc};
    auto map_word = [&](uint32_t i) -> uint16_t {
        const size_t b = (size_t(i) * 2) % spritemap_.size();
        return uint16_t(spritemap_[b] | (spritemap_[b + 1] << 8));
    };
    const int s = c.scale;
    const bool ground_rule = !eye.mono() && road_depth_.active();

    for (int offs = 0; offs < 0x700 / 2; offs += 4) {
        const uint16_t w0 = spriteram_.w(size_t(offs)), w1 = spriteram_.w(size_t(offs) + 1);
        const uint16_t w2 = spriteram_.w(size_t(offs) + 2), w3 = spriteram_.w(size_t(offs) + 3);
        int zoomy = (w0 & 0xfe00) >> 9;
        int y = w0 & 0x1ff;
        const int tilenum = w1 & 0x7ff;
        const int priority = (w2 & 0x8000) >> 15;
        const int flipx = (w2 & 0x4000) >> 14;
        const int flipy = (w2 & 0x2000) >> 13;
        int x = w2 & 0x1ff;
        const int color = (w3 & 0xff00) >> 8;
        int zoomx = w3 & 0x7f;
        if (!tilenum) continue;

        // Crash effects come out of the screen. Their zoom is capped at the
        // car's, so their size says little about depth; what the game does
        // with them does: smoke puffs leave the car and grow as they drift
        // back towards you, the fireball swells from the car, and the
        // wreckage (tyre, wing) flies at the camera, growing all the way.
        // Colour banks: 0x92 smoke, 0x99 fireball, 0x9a wreckage.
        float inv = float(zoomy + 1) / float(CAR_ZOOMY + 1);
        bool effect = true;
        if (color == 0x92) inv = 1.0f + std::max(0, zoomy - 40) / 128.0f * 0.9f;
        else if (color == 0x99) inv = 1.0f + float(zoomy) / 128.0f * 0.5f;
        else if (color == 0x9a) inv = 1.0f + std::max(0, zoomy - 32) / 96.0f * 2.0f;
        else effect = false;
        // effects may come further out than the pop-out limit for the scenery
        stereo::Eye fx_eye = eye;
        if (effect) fx_eye.inv_max = 1.0f + std::max(0.0f, eye.inv_max - 1.0f) * 3.0f;
        const stereo::Eye& se = effect ? fx_eye : eye;
        const int shift = se.shift_px(inv, s);
        const uint32_t map_offset = uint32_t(tilenum) << 7;
        zoomx += 1;
        zoomy += 1;
        y += SPRITE_Y_OFFS;
        y += (128 - zoomy);
        if (x > 0x140) x -= 0x200;
        if (y > 0x140) y -= 0x200;

        const uint32_t pmask = primasks[priority] | (1u << 31);
        for (int chunk = 0; chunk < 128; ++chunk) {
            const int k = chunk % 8, j = chunk / 8;
            const int px = flipx ? (7 - k) : k;
            const int py = flipy ? (15 - j) : j;
            const uint16_t code = map_word(map_offset + uint32_t(px + (py << 3)));
            const int curx = x + (k * zoomx) / 8;
            const int cury = y + (j * zoomy) / 16;
            const int zx = x + ((k + 1) * zoomx) / 8 - curx;
            const int zy = y + ((j + 1) * zoomy) / 16 - cury;
            if (zx <= 0 || zy <= 0) continue;
            const uint32_t tcode = code % uint32_t(gfx_obj_.count);
            if (gfx_obj_.empty[tcode]) continue;
            const uint8_t* tile = gfx_obj_.tile(tcode); // 16 x 8

            const int W = zx * s, H = zy * s;
            const int X0n = curx * s;
            const int Y0 = (cury - c.y0) * s;
            const int ys = std::max(0, -Y0), ye = std::min(H, c.h - Y0);
            if (ys >= ye) continue;
            const int pen_base = color << 4;
            uint8_t sxtab[16 * 16];
            for (int xx = 0; xx < W; ++xx) {
                const int sx = (xx * 16) / W;
                sxtab[xx] = uint8_t(flipx ? 15 - sx : sx);
            }
            for (int yy = ys; yy < ye; ++yy) {
                int sy = (yy * 8) / H;
                if (flipy) sy = 7 - sy;
                const uint8_t* srow = tile + sy * 16;
                const int line = (Y0 + yy) / s;
                const float row_inv = (ground_rule && !effect) ? std::max(inv, road_depth_.inv(0, line)) : inv;
                const int rshift = (row_inv == inv) ? shift : eye.shift_px(row_inv, s);
                const int RX0 = X0n + rshift;
                const int rxs = std::max(0, -RX0), rxe = std::min(W, c.w - RX0);
                if (rxs >= rxe) continue;
                uint16_t* dp = c.pen.data() + size_t(Y0 + yy) * c.w + RX0;
                uint8_t*  pp = c.pri.data() + size_t(Y0 + yy) * c.w + RX0;
                for (int xx = rxs; xx < rxe; ++xx) {
                    const uint8_t pix = srow[sxtab[xx]];
                    if (!pix) continue;
                    if (((1u << (pp[xx] & 0x1f)) & pmask) == 0) dp[xx] = uint16_t(pen_base + pix);
                    pp[xx] = 31;
                }
            }
        }
    }
}

void ContCirc::render(const RenderOptions& opt, Image& out)
{
    Canvas& c = canvas_[opt.eye.sign > 0 ? 1 : 0];
    c.setup(SCREEN_W, SCREEN_H, FIRST_ROW, std::clamp(opt.scale, 1, 16));
    const bool flat = !road_depth_.active();
    stereo::Eye e = flat ? stereo::Eye{} : opt.eye;
    const int s = c.scale;

    c.clear(0);
    const int bottom = scn_.bottom_layer();
    scn_.draw(bottom, c, true, 0, e.shift_px(stereo::INV_FAR, s));
    scn_.draw(bottom ^ 1, c, false, 1, e.shift_px(stereo::INV_NEAR_BG, s));
    rod_.draw(c, road_params_, [&](int y) { return e.shift_px(road_depth_.inv(0, y - FIRST_ROW), s); });
    scn_.draw(2, c, false, 4, e.shift_px(e.inv_hud, s));
    draw_sprites(c, e);

    out.resize(c.w, c.h);
    const uint32_t* pal = pcr_.rgba();
    for (size_t i = 0; i < out.px.size(); ++i) out.px[i] = pal[c.pen[i] & 0xfff];
}

} // namespace vp
