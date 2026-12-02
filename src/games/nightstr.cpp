#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/nightstr.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "core/state.h"

namespace vp {

using taitoz::Mem16;

// ---------------------------------------------------------------------------
// ROM set: MAME 'nightstr' (World). Layout from MAME 0.139u1 taito_z.c.
// ---------------------------------------------------------------------------
static std::vector<RegionSpec> nightstr_regions()
{
    using L = LoadType;
    return {
        {"maincpu", 0x80000, {
            {"b91-45.bin", 0x7ad63421, 0x20000, 0x00000, L::Even16},
            {"b91-44.bin", 0x4bc30adf, 0x20000, 0x00001, L::Even16},
            {"b91-43.bin", 0x3e6f727a, 0x20000, 0x40000, L::Even16},
            {"b91-47.bin", 0x9f778e03, 0x20000, 0x40001, L::Even16}}},
        {"sub", 0x40000, {
            {"b91-39.bin", 0x725b23ae, 0x20000, 0x00000, L::Even16},
            {"b91-40.bin", 0x81fb364d, 0x20000, 0x00001, L::Even16}}},
        {"audiocpu", 0x2c000, {
            {"b91-41.bin", 0x2694bb42, 0x04000, 0x00000, L::Bytes},
            {"b91-41.bin", 0x2694bb42, 0x1c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x80000, {{"b91-11.bin", 0xfff8ce31, 0x80000, 0, L::Bytes}}},
        {"gfx2", 0x200000, {
            {"b91-04.bin", 0x8ca1970d, 0x80000, 0, L::Byte32},
            {"b91-03.bin", 0xcd5fed39, 0x80000, 1, L::Byte32},
            {"b91-02.bin", 0x457c64b8, 0x80000, 2, L::Byte32},
            {"b91-01.bin", 0x3731d94f, 0x80000, 3, L::Byte32}}},
        {"gfx3", 0x80000, {{"b91-10.bin", 0x1d8f05b4, 0x80000, 0, L::Bytes}}},
        {"gfx4", 0x200000, {
            {"b91-08.bin", 0x66f35c34, 0x80000, 0, L::Byte32},
            {"b91-07.bin", 0x4d8ec6cf, 0x80000, 1, L::Byte32},
            {"b91-06.bin", 0xa34dc839, 0x80000, 2, L::Byte32},
            {"b91-05.bin", 0x5e72ac90, 0x80000, 3, L::Byte32}}},
        {"user1", 0x80000, {{"b91-09.bin", 0x5f247ca2, 0x80000, 0, L::Bytes}}},
        {"ymsnd", 0x100000, {
            {"b91-13.bin", 0x8c7bf0f5, 0x80000, 0x00000, L::Bytes},
            {"b91-12.bin", 0xda77c7af, 0x80000, 0x80000, L::Bytes}}},
        {"ymsnd.deltat", 0x80000, {{"b91-14.bin", 0x6bc314d3, 0x80000, 0, L::Bytes}}},
    };
}

static const GfxLayout tile16x16_layout = {
    16, 16, 4,
    {0, 8, 16, 24},
    {32, 33, 34, 35, 36, 37, 38, 39, 0, 1, 2, 3, 4, 5, 6, 7},
    {0 * 64, 1 * 64, 2 * 64, 3 * 64, 4 * 64, 5 * 64, 6 * 64, 7 * 64,
     8 * 64, 9 * 64, 10 * 64, 11 * 64, 12 * 64, 13 * 64, 14 * 64, 15 * 64},
    64 * 16};

static const GfxLayout charlayout = {
    8, 8, 4,
    {0, 1, 2, 3},
    {2 * 4, 3 * 4, 0 * 4, 1 * 4, 6 * 4, 7 * 4, 4 * 4, 5 * 4},
    {0 * 32, 1 * 32, 2 * 32, 3 * 32, 4 * 32, 5 * 32, 6 * 32, 7 * 32},
    32 * 8};

// Native screen: 320 x 240 visible, MAME bitmap rows 16-255 (as Chase H.Q.).
static constexpr int SCREEN_W = 320, SCREEN_H = 240, FIRST_ROW = 16;
static constexpr int CPU_CLOCK = 12000000, FPS = 60, SLICES = 256;
static constexpr int ADC_DELAY = 10000;   // MAME: IRQ 6 10000 cycles after a stick write
// Depth. The player's craft (sprite entry 254) is always drawn at full zoom
// (0x7f): it is the screen plane, and sprites use (zoomY + 1) / 128. Its
// shadow (entry 253, map entry 0x22d) lies on the ground at the craft's
// depth; at full zoom it sits on road row 241 (258 measured with the craft
// higher), so road row g is at inverse depth g / 245. The road ROM is
// distance-scaled like the other Taito Z games (row g is 2g + 1 px wide) and
// is used for tunnel ceilings too, with the same rows.
// Objects here fly above the road, so the "ground rule" of the driving games
// (rows below an object take the road's depth) does not apply.
static constexpr int CAR_ZOOMY = 0x7f;
static constexpr float CAR_ROW = 245.0f;

// ---------------------------------------------------------------------------
// CPU A: 0x000000 ROM, 0x100000 RAM, 0x110000 shared, 0x400000 I/O,
// 0x800000 CPU control, 0x820000 sound, 0xa00000 palette, 0xc00000 tilemaps,
// 0xd00000 sprites, 0xe00000 motors, 0xe40000 stick A/D
// ---------------------------------------------------------------------------
struct NightStr::BusA : Bus {
    NightStr& m;
    explicit BusA(NightStr& g) : m(g) {}

    uint16_t read16(uint32_t a) override
    {
        if (a < 0x080000) return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        if (a >= 0x100000 && a < 0x110000) return m.ram_a_.r16(a - 0x100000);
        if (a >= 0x110000 && a < 0x114000) return m.shared_.r16(a - 0x110000);
        if (a >= 0x400000 && a < 0x400010) {
            const int port = int((a - 0x400000) >> 1);
            if (port == 4) return m.ioc_.regs[4];
            return m.ioc_.port_in[size_t(port)];
        }
        if (a == 0x820002) return m.syt_.master_comm_r();
        if (a >= 0xa00000 && a < 0xa00008) return (a & 6) == 2 ? m.pcr_.read_data() : 0xff;
        if (a >= 0xc00000 && a < 0xc10000) return m.scn_.ram.r16(a - 0xc00000);
        if (a >= 0xc20000 && a < 0xc20010) return m.scn_.ctrl_r16(a - 0xc20000);
        if (a >= 0xd00000 && a < 0xd00800) return m.spriteram_.r16(a - 0xd00000);
        if (a >= 0xe40000 && a < 0xe40008) return m.stick_[(a - 0xe40000) >> 1];
        return 0;
    }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = read16(a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override
    {
        if (a < 0x080000) return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        return read16(a);
    }
    void write16(uint32_t a, uint16_t v) override
    {
        if (a >= 0x100000 && a < 0x110000) { m.ram_a_.w16(a - 0x100000, v); return; }
        if (a >= 0x110000 && a < 0x114000) { m.shared_.w16(a - 0x110000, v); return; }
        if (a >= 0x400000 && a < 0x400010) { m.ioc_.regs[((a - 0x400000) >> 1) & 7] = uint8_t(v); return; }
        if (a == 0x800000) { m.cpua_ctrl_w(v); return; }
        if (a == 0x820000) { m.syt_.master_port_w(uint8_t(v)); return; }
        if (a == 0x820002) { m.syt_.master_comm_w(uint8_t(v)); return; }
        if (a == 0xa00000) { m.pcr_.write_addr(v); return; }
        if (a == 0xa00002) { m.pcr_.write_data(v); return; }
        if (a >= 0xc00000 && a < 0xc10000) { m.scn_.ram.w16(a - 0xc00000, v); return; }
        if (a >= 0xc20000 && a < 0xc20010) { m.scn_.ctrl_w16(a - 0xc20000, v); return; }
        if (a >= 0xd00000 && a < 0xd00800) { m.spriteram_.w16(a - 0xd00000, v); return; }
        if (a >= 0xe40000 && a < 0xe40008) { m.adc_countdown_ = ADC_DELAY; return; }
        // 0xe00000 motor outputs ignored
    }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a >= 0x100000 && a < 0x110000) { m.ram_a_.w8(a - 0x100000, v); return; }
        if (a >= 0x110000 && a < 0x114000) { m.shared_.w8(a - 0x110000, v); return; }
        if (a >= 0x400000 && a < 0x400010) { if (a & 1) m.ioc_.regs[((a - 0x400000) >> 1) & 7] = v; return; }
        if (a == 0x800001) { m.cpua_ctrl_w(v); return; }
        if (a == 0x800000) { m.cpua_ctrl_w(uint16_t(v << 8)); return; }
        if (a == 0x820001) { m.syt_.master_port_w(v); return; }
        if (a == 0x820003) { m.syt_.master_comm_w(v); return; }
        if (a >= 0xa00000 && a < 0xa00004) {
            if ((a & ~1u) == 0xa00000) m.pcr_.write_addr(v); else m.pcr_.write_data(v);
            return;
        }
        if (a >= 0xc00000 && a < 0xc10000) { m.scn_.ram.w8(a - 0xc00000, v); return; }
        if (a >= 0xc20000 && a < 0xc20010) { m.scn_.ctrl_w8(a - 0xc20000, v); return; }
        if (a >= 0xd00000 && a < 0xd00800) { m.spriteram_.w8(a - 0xd00000, v); return; }
        if (a >= 0xe40000 && a < 0xe40008) { m.adc_countdown_ = ADC_DELAY; return; }
    }
};

// ---------------------------------------------------------------------------
// CPU B: 0x000000 ROM, 0x100000 RAM, 0x104000 shared, 0x800000 road
// ---------------------------------------------------------------------------
struct NightStr::BusB : Bus {
    NightStr& m;
    explicit BusB(NightStr& g) : m(g) {}

    uint16_t read16(uint32_t a) override
    {
        if (a < 0x040000) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        if (a >= 0x100000 && a < 0x104000) return m.ram_b_.r16(a - 0x100000);
        if (a >= 0x104000 && a < 0x108000) return m.shared_.r16(a - 0x104000);
        if (a >= 0x800000 && a < 0x802000) return m.rod_.ram.r16(a - 0x800000);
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
        if (a >= 0x100000 && a < 0x104000) { m.ram_b_.w16(a - 0x100000, v); return; }
        if (a >= 0x104000 && a < 0x108000) { m.shared_.w16(a - 0x104000, v); return; }
        if (a >= 0x800000 && a < 0x802000) { m.rod_.ram.w16(a - 0x800000, v); return; }
    }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a >= 0x100000 && a < 0x104000) { m.ram_b_.w8(a - 0x100000, v); return; }
        if (a >= 0x104000 && a < 0x108000) { m.shared_.w8(a - 0x104000, v); return; }
        if (a >= 0x800000 && a < 0x802000) { m.rod_.ram.w8(a - 0x800000, v); return; }
    }
};

// ---------------------------------------------------------------------------

NightStr::NightStr()
{
    info_.id = "nightstr";
    info_.title = "Night Striker (World)";
    info_.year = "1989";
    info_.maker = "Taito";
    info_.native_width = SCREEN_W;
    info_.native_height = SCREEN_H;
    info_.refresh = FPS;
    info_.controls = ControlStyle::Flight;
}

NightStr::~NightStr() = default;

bool NightStr::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    if (!roms_.build(nightstr_regions(), err)) return false;

    rom_a_ = roms_.region("maincpu");
    rom_b_ = roms_.region("sub");
    road_rom_ = roms_.region("gfx3");
    spritemap_ = roms_.region("user1");
    const auto& g1 = roms_.region("gfx1");
    const auto& g2 = roms_.region("gfx2");
    const auto& g4 = roms_.region("gfx4");
    gfx_scr_ = decode_gfx(charlayout, g1.data(), g1.size());
    gfx_obja_ = decode_gfx(tile16x16_layout, g2.data(), g2.size());
    gfx_objb_ = decode_gfx(tile16x16_layout, g4.data(), g4.size());
    VP_INFO("nightstr: decoded %d SCR tiles, %d + %d OBJ tiles", gfx_scr_.count, gfx_obja_.count, gfx_objb_.count);

    scn_.set_gfx(&gfx_scr_);
    rod_.set_gfx(&road_rom_);

    bus_a_ = std::make_unique<BusA>(*this);
    bus_b_ = std::make_unique<BusB>(*this);
    cpu_a_ = std::make_unique<M68000>(*bus_a_, "maincpu");
    cpu_b_ = std::make_unique<M68000>(*bus_b_, "sub");
    sound_.attach(&roms_.region("audiocpu"), &roms_.region("ymsnd"), &roms_.region("ymsnd.deltat"), &syt_);
    sound_.fm_gain = 2.0f; // MAME: nightstr routes the YM2610 at 2.0

    reset();
    return true;
}

void NightStr::reset()
{
    ram_a_.clear(); shared_.clear(); ram_b_.clear(); spriteram_.clear();
    scn_.reset(); rod_.reset(); pcr_.reset(); syt_.reset();
    sound_.reset();
    ioc_ = taitoz::TaitoIOC{};
    cpua_ctrl_ = 0xff;
    adc_countdown_ = -1;
    cpu_a_->reset();
    cpu_b_->reset();
    cpu_b_->set_halted(false);
}

void NightStr::cpua_ctrl_w(uint16_t v)
{
    if ((v & 0xff00) && ((v & 0xff) == 0)) v >>= 8;
    cpua_ctrl_ = v;
    const bool hold = !(v & 1); // bit 0 releases CPU B from reset
    if (cpu_b_->halted() && !hold) cpu_b_->reset();
    cpu_b_->set_halted(hold);
    if (cpu_a_.get() == M68000::active()) cpu_a_->end_timeslice();
}

void NightStr::apply_inputs(const Inputs& in)
{
    auto& p = ioc_.port_in;
    uint8_t dswa = 0xfe;                     // upright, demo sounds on, 1 coin 1 credit
    if (in.test) dswa &= ~0x04;
    p[0] = dswa;
    p[1] = 0xff;                             // normal difficulty, 5 shields, continues on
    uint8_t in0 = 0xff;                      // all active low
    if (in.coin1) in0 &= ~0x20;
    if (in.coin2) in0 &= ~0x10;
    if (in.service) in0 &= ~0x40;
    p[2] = in0;
    p[3] = 0xff;
    const float sx = std::clamp(in.steer, -1.0f, 1.0f);
    const float sy = std::clamp(in.stick_y, -1.0f, 1.0f);
    uint8_t in2 = 0xff;
    if (in.start1) in2 &= ~0x01;
    if (sy < -0.5f) in2 &= ~0x04;
    if (sy > 0.5f) in2 &= ~0x08;
    if (sx < -0.5f) in2 &= ~0x10;
    if (sx > 0.5f) in2 &= ~0x20;
    if (in.fire) in2 &= ~0x40;
    if (in.fire2) in2 &= ~0x80;
    p[7] = in2;
    // analogue stick: 0x80 centre; Y is reversed (MAME PORT_REVERSE)
    stick_[0] = uint8_t(std::clamp(0x80 + int(std::lround(sx * 127.0f)), 0, 255));
    stick_[1] = uint8_t(std::clamp(0x80 - int(std::lround(sy * 127.0f)), 0, 255));
    stick_[2] = 0x80;
    stick_[3] = 0x80;
}

void NightStr::run_frame(const Inputs& in)
{
    apply_inputs(in);
    cpu_a_->assert_irq(4);
    if (!cpu_b_->halted()) cpu_b_->assert_irq(4);
    const int per_frame = CPU_CLOCK / FPS;
    const int z80_per_frame = taitoz::TaitoSound::Z80_CLOCK / FPS;
    int done = 0, zdone = 0;
    for (int s = 0; s < SLICES; ++s) {
        const int target = int((int64_t(per_frame) * (s + 1)) / SLICES);
        const int ztarget = int((int64_t(z80_per_frame) * (s + 1)) / SLICES);
        const int n = target - done;
        cpu_a_->run(n);
        cpu_b_->run(n);
        sound_.run(ztarget - zdone);
        if (adc_countdown_ >= 0) {
            adc_countdown_ -= n;
            if (adc_countdown_ < 0) cpu_a_->assert_irq(6); // A/D conversion done
        }
        done = target;
        zdone = ztarget;
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> NightStr::save_state() const
{
    StateWriter w;
    w.tag("VPOINT-NIGHTSTR-1");
    w.blob(cpu_a_->save());
    w.blob(cpu_b_->save());
    for (const Mem16* m : {&ram_a_, &shared_, &ram_b_, &spriteram_, &scn_.ram, &rod_.ram}) w.blob(m->b);
    w.bytes(scn_.ctrl, sizeof scn_.ctrl);
    pcr_.save(w);
    ioc_.save(w);
    syt_.save(w);
    w.put(cpua_ctrl_);
    w.put(adc_countdown_);
    w.blob(sound_.save());
    return w.data;
}

bool NightStr::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("VPOINT-NIGHTSTR-1");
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
    r.get(cpua_ctrl_);
    r.get(adc_countdown_);
    r.blob(snd);
    if (!r.ok || !cpu_a_->load(a) || !cpu_b_->load(b) || !sound_.load(snd)) return false;
    for (int i = 0; i < 6; ++i) dst[i]->b = mems[size_t(i)];
    return true;
}

// ---------------------------------------------------------------------------
// Debugging
// ---------------------------------------------------------------------------
void NightStr::dump_sprites(FILE* f) const
{
    for (int i = 0; i < 256; ++i) {
        const uint16_t w0 = spriteram_.w(size_t(i) * 4), w1 = spriteram_.w(size_t(i) * 4 + 1);
        const uint16_t w2 = spriteram_.w(size_t(i) * 4 + 2), w3 = spriteram_.w(size_t(i) * 4 + 3);
        if (!(w3 & 0x7ff)) continue;
        const int zoomy = w0 >> 9;
        int y = (w0 & 0x1ff) + 7 + (128 - (zoomy + 1));
        int x = w2 & 0x1ff;
        if (x > 0x140) x -= 0x200;
        if (y > 0x140) y -= 0x200;
        std::fprintf(f, "  spr %3d tile %03x zx %02x zy %02x x %4d y %4d bottom %4d pri %d col %02x\n", i, w3 & 0x7ff, w1 & 0x7f,
                     zoomy, x, y - FIRST_ROW, y + zoomy + 1 - FIRST_ROW, w1 >> 15, (w1 >> 7) & 0xff);
    }
}

void NightStr::dump_road(FILE* f) const
{
    std::fprintf(f, "road ctrl %04x  cpua_ctrl %02x\n", rod_.control(), cpua_ctrl_);
    for (int line = 0; line < SCREEN_H; line += 4) {
        int ga, gb;
        rod_.line_gfx(line + FIRST_ROW, road_params_, ga, gb);
        float wa, wb;
        rod_.line_widths(line + FIRST_ROW, road_params_, wa, wb);
        std::fprintf(f, "  line %3d  A gfx %4d width %6.1f | B gfx %4d width %6.1f | inv %.3f\n", line, ga, wa, gb, wb,
                     road_depth_.inv(0, line));
    }
}

// ---------------------------------------------------------------------------
// Rendering (MAME: Chase H.Q.'s screen update)
// ---------------------------------------------------------------------------
float NightStr::road_inv_for_row(int g) const
{
    if (g < 0) return 0.0f;     // no road on this line (sky, or the tunnel's far end)
    if (g >= 512) g -= 512;     // road B: same geometry
    return (float(g) + 0.5f) / CAR_ROW;
}

void NightStr::begin_render(const stereo::Settings&)
{
    road_depth_.begin(SCREEN_H);
    for (int line = 0; line < SCREEN_H; ++line) {
        int ga, gb;
        rod_.line_gfx(line + FIRST_ROW, road_params_, ga, gb);
        road_depth_.set_line_inv(0, line, road_inv_for_row(ga >= 0 ? ga : gb));
    }
    road_depth_.finish_direct();
}

void NightStr::draw_sprites(Canvas& c, const stereo::Eye& eye) const
{
    // MAME chasehq_draw_sprites_16x16
    static const uint32_t primasks[2] = {0xf0, 0xfc};
    auto map_word = [&](uint32_t i) -> uint16_t {
        const size_t b = (size_t(i) * 2) % spritemap_.size();
        return uint16_t(spritemap_[b] | (spritemap_[b + 1] << 8));
    };
    const int s = c.scale;

    for (int offs = 0x800 / 2 - 4; offs >= 0; offs -= 4) {
        const uint16_t w0 = spriteram_.w(size_t(offs)), w1 = spriteram_.w(size_t(offs) + 1);
        const uint16_t w2 = spriteram_.w(size_t(offs) + 2), w3 = spriteram_.w(size_t(offs) + 3);
        int zoomy = (w0 & 0xfe00) >> 9;
        int y = w0 & 0x1ff;
        const int priority = (w1 & 0x8000) >> 15;
        const int color = (w1 & 0x7f80) >> 7;
        int zoomx = w1 & 0x7f;
        const int flipy = (w2 & 0x8000) >> 15;
        const int flipx = (w2 & 0x4000) >> 14;
        int x = w2 & 0x1ff;
        const int tilenum = w3 & 0x7ff;
        if (!tilenum) continue;

        const float inv = float(zoomy + 1) / float(CAR_ZOOMY + 1);
        const int shift = eye.shift_px(inv, s);
        zoomx += 1;
        zoomy += 1;
        y += 7;
        y += (128 - zoomy);
        if (x > 0x140) x -= 0x200;
        if (y > 0x140) y -= 0x200;

        int cols, map_offset;
        const GfxSet* gfx;
        if ((zoomx - 1) & 0x40)        { cols = 8; map_offset = tilenum << 6; gfx = &gfx_obja_; }
        else if ((zoomx - 1) & 0x20)   { cols = 4; map_offset = (tilenum << 5) + 0x20000; gfx = &gfx_objb_; }
        else                           { cols = 2; map_offset = (tilenum << 4) + 0x30000; gfx = &gfx_objb_; }

        const uint32_t pmask = primasks[priority] | (1u << 31);
        for (int chunk = 0; chunk < cols * 8; ++chunk) {
            const int j = chunk / cols, k = chunk % cols;
            const int px = flipx ? (cols - 1 - k) : k;
            const int py = flipy ? (7 - j) : j;
            const uint16_t code = map_word(uint32_t(map_offset + px + py * cols));
            const int curx = x + (k * zoomx) / cols;
            const int cury = y + (j * zoomy) / 8;
            const int zx = x + ((k + 1) * zoomx) / cols - curx;
            const int zy = y + ((j + 1) * zoomy) / 8 - cury;
            if (zx <= 0 || zy <= 0) continue;
            const uint32_t tcode = code % uint32_t(gfx->count);
            if (gfx->empty[tcode]) continue;
            const uint8_t* tile = gfx->tile(tcode);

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
                int sy = (yy * 16) / H;
                if (flipy) sy = 15 - sy;
                const uint8_t* srow = tile + sy * 16;
                const int RX0 = X0n + shift;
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

void NightStr::render(const RenderOptions& opt, Image& out)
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
