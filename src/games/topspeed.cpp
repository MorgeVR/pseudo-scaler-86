#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/topspeed.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "core/log.h"
#include "video/road_feel.h"
#include "core/state.h"

namespace vp {

using taitoz::Mem16;

// ---------------------------------------------------------------------------
// ROM sets (MAME 0.139u1 topspeed.c)
// ---------------------------------------------------------------------------
static std::vector<RegionSpec> common_regions()
{
    using L = LoadType;
    return {
        {"audiocpu", 0x1c000, {
            {"b14-25.67", 0x9eab28ef, 0x04000, 0x00000, L::Bytes},
            {"b14-25.67", 0x9eab28ef, 0x0c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x40000, {
            {"b14-07.54", 0xc6025fff, 0x20000, 0x00000, L::Even16},
            {"b14-06.52", 0xb4e2536e, 0x20000, 0x00001, L::Even16}}},
        {"adpcm", 0x20000, {
            {"b14-28.103", 0xdf11d0ae, 0x10000, 0x00000, L::Bytes},
            {"b14-29.109", 0x7ad983e7, 0x10000, 0x10000, L::Bytes}}},
    };
}

static std::vector<RegionSpec> topspeed_regions()
{
    using L = LoadType;
    auto r = common_regions();
    r.push_back({"maincpu", 0x100000, {
        {"b14-67-1.11", 0x23f17616, 0x10000, 0x00000, L::Even16},
        {"b14-68-1.9", 0x835659d9, 0x10000, 0x00001, L::Even16},
        {"b14-54.24", 0x172924d5, 0x20000, 0x80000, L::Even16},
        {"b14-52.26", 0xe1b5b2a1, 0x20000, 0x80001, L::Even16},
        {"b14-55.23", 0xa1f15499, 0x20000, 0xc0000, L::Even16},
        {"b14-53.25", 0x04a04f5f, 0x20000, 0xc0001, L::Even16}}});
    r.push_back({"sub", 0x20000, {
        {"b14-69.80", 0xd652e300, 0x10000, 0x00000, L::Even16},
        {"b14-70.81", 0xb720592b, 0x10000, 0x00001, L::Even16}}});
    r.push_back({"gfx2", 0x200000, {
        {"b14-48.16", 0x30c7f265, 0x20000, 0x000003, L::Skip8}, {"b14-49.12", 0x32ba4265, 0x20000, 0x100003, L::Skip8},
        {"b14-50.8", 0xec1ef311, 0x20000, 0x000007, L::Skip8},  {"b14-51.4", 0x35041c5f, 0x20000, 0x100007, L::Skip8},
        {"b14-44.15", 0x9f6c030e, 0x20000, 0x000002, L::Skip8}, {"b14-45.11", 0x63e4ce03, 0x20000, 0x100002, L::Skip8},
        {"b14-46.7", 0xd489adf2, 0x20000, 0x000006, L::Skip8},  {"b14-47.3", 0xb3a1f75b, 0x20000, 0x100006, L::Skip8},
        {"b14-40.14", 0xfa2a3cb3, 0x20000, 0x000001, L::Skip8}, {"b14-41.10", 0x09455a14, 0x20000, 0x100001, L::Skip8},
        {"b14-42.6", 0xab51f53c, 0x20000, 0x000005, L::Skip8},  {"b14-43.2", 0x1e6d2b38, 0x20000, 0x100005, L::Skip8},
        {"b14-36.13", 0x20a7c1b8, 0x20000, 0x000000, L::Skip8}, {"b14-37.9", 0x801b703b, 0x20000, 0x100000, L::Skip8},
        {"b14-38.5", 0xde0c213e, 0x20000, 0x000004, L::Skip8},  {"b14-39.1", 0x798c28c5, 0x20000, 0x100004, L::Skip8}}});
    return r;
}

static std::vector<RegionSpec> fullthrl_regions()
{
    using L = LoadType;
    auto r = common_regions();
    r.push_back({"maincpu", 0x100000, {
        {"b14-67", 0x284c943f, 0x10000, 0x00000, L::Even16},
        {"b14-68", 0x54cf6196, 0x10000, 0x00001, L::Even16},
        {"b14-05", 0x6557e9d8, 0x80000, 0x80000, L::WordSwap16}}});
    r.push_back({"sub", 0x20000, {
        {"b14-69.80", 0xd652e300, 0x10000, 0x00000, L::Even16},
        {"b14-71", 0xf7081727, 0x10000, 0x00001, L::Even16}}});
    r.push_back({"gfx2", 0x200000, {
        {"b14-01", 0x84a56f37, 0x80000, 0, L::Byte32},
        {"b14-02", 0x6889186b, 0x80000, 1, L::Byte32},
        {"b14-03", 0xd1ed9e71, 0x80000, 2, L::Byte32},
        {"b14-04", 0xb63f0519, 0x80000, 3, L::Byte32}}});
    return r;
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

// Native screen: 320 x 240 visible, MAME bitmap rows 16-255.
static constexpr int SCREEN_W = 320, FIRST_ROW = 16;
static constexpr int CPU_CLOCK = 12000000, FPS = 60, SLICES = 256;
static constexpr int IRQ6_AT = 200000 - 500; // MAME: IRQ 6 this many cycles after the VBLANK IRQ 5
// Depth. The player's car is drawn at full zoom (0x7f) and its wheels touch
// the road on the bottom line of the screen (measured: content bottom of
// sprite 0 is line 235-245 during a race), so it is the screen plane and
// sprites use (zoomY + 1) / 128. The road is a tilemap with no distance
// encoded, so its depth comes from flat-ground perspective: inverse depth
// grows linearly from the vanishing line H0 to the car's line. H0 is found
// each frame from how the road's width grows near the horizon (width =
// c x (line - H0)), which does not depend on how wide the road is.
static constexpr int CAR_ZOOMY = 0x7f;
static constexpr float CAR_LINE = 239.0f;

static uint32_t pal_conv(uint16_t v) { return taitoz::TC0110PCR::to_rgba(v); }

// ---------------------------------------------------------------------------
// CPU A
// ---------------------------------------------------------------------------
struct TopSpeed::BusA : Bus {
    TopSpeed& m;
    explicit BusA(TopSpeed& g) : m(g) {}

    uint16_t read16(uint32_t a) override
    {
        if (a < 0x100000) return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        if (a >= 0x400000 && a < 0x410000) return m.shared_.r16(a - 0x400000);
        if (a >= 0x500000 && a < 0x504000) return m.palram_.r16(a - 0x500000);
        if (a == 0x7e0002) return m.syt_.master_comm_r();
        if (a >= 0x800000 && a < 0x810000) return m.ram_a_.r16(a - 0x800000);
        if (a >= 0xa00000 && a < 0xa10000) return m.scn1_.ram.r16(a - 0xa00000);
        if (a >= 0xb00000 && a < 0xb10000) return m.scn2_.ram.r16(a - 0xb00000);
        if (a >= 0xd00000 && a < 0xd01000) return m.spriteram_.r16(a - 0xd00000);
        if (a >= 0xe00000 && a < 0xe10000) return m.spritemap_.r16(a - 0xe00000);
        return 0;
    }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = read16(a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override
    {
        if (a < 0x100000) return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        return read16(a);
    }
    void pal_w(uint32_t off)
    {
        const uint32_t i = (off >> 1) & 0x1fff;
        m.pal_rgba_[i] = pal_conv(m.palram_.w(i));
    }
    static bool scn_regs(uint32_t a, uint32_t base, topspeed::PC080SN& c, uint16_t v)
    {
        if (a >= base + 0x20000 && a < base + 0x20004) { c.yscroll_w(int((a - base - 0x20000) >> 1), v); return true; }
        if (a >= base + 0x40000 && a < base + 0x40004) { c.xscroll_w(int((a - base - 0x40000) >> 1), v); return true; }
        if (a >= base + 0x50000 && a < base + 0x50004) { c.ctrl_w(int((a - base - 0x50000) >> 1), v); return true; }
        return false;
    }
    void write16(uint32_t a, uint16_t v) override
    {
        if (a >= 0x400000 && a < 0x410000) { m.shared_.w16(a - 0x400000, v); return; }
        if (a >= 0x500000 && a < 0x504000) { m.palram_.w16(a - 0x500000, v); pal_w(a - 0x500000); return; }
        if (a == 0x600002) { m.cpua_ctrl_w(v); return; }
        if (a == 0x7e0000) { m.syt_.master_port_w(uint8_t(v)); return; }
        if (a == 0x7e0002) { m.syt_.master_comm_w(uint8_t(v)); return; }
        if (a >= 0x800000 && a < 0x810000) { m.ram_a_.w16(a - 0x800000, v); return; }
        if (a >= 0xa00000 && a < 0xa10000) { m.scn1_.ram.w16(a - 0xa00000, v); return; }
        if (a >= 0xb00000 && a < 0xb10000) { m.scn2_.ram.w16(a - 0xb00000, v); return; }
        if (scn_regs(a, 0xa00000, m.scn1_, v) || scn_regs(a, 0xb00000, m.scn2_, v)) return;
        if (a >= 0xd00000 && a < 0xd01000) { m.spriteram_.w16(a - 0xd00000, v); return; }
        if (a >= 0xe00000 && a < 0xe10000) { m.spritemap_.w16(a - 0xe00000, v); return; }
    }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a >= 0x400000 && a < 0x410000) { m.shared_.w8(a - 0x400000, v); return; }
        if (a >= 0x500000 && a < 0x504000) { m.palram_.w8(a - 0x500000, v); pal_w(a - 0x500000); return; }
        if (a == 0x600003) { m.cpua_ctrl_w(v); return; }
        if (a == 0x600002) { m.cpua_ctrl_w(uint16_t(v << 8)); return; }
        if (a == 0x7e0001) { m.syt_.master_port_w(v); return; }
        if (a == 0x7e0003) { m.syt_.master_comm_w(v); return; }
        if (a >= 0x800000 && a < 0x810000) { m.ram_a_.w8(a - 0x800000, v); return; }
        if (a >= 0xa00000 && a < 0xa10000) { m.scn1_.ram.w8(a - 0xa00000, v); return; }
        if (a >= 0xb00000 && a < 0xb10000) { m.scn2_.ram.w8(a - 0xb00000, v); return; }
        if (a >= 0xd00000 && a < 0xd01000) { m.spriteram_.w8(a - 0xd00000, v); return; }
        if (a >= 0xe00000 && a < 0xe10000) { m.spritemap_.w8(a - 0xe00000, v); return; }
        // scroll / control registers are word-only on this board
    }
};

// ---------------------------------------------------------------------------
// CPU B: inputs and motor CPU
// ---------------------------------------------------------------------------
struct TopSpeed::BusB : Bus {
    TopSpeed& m;
    explicit BusB(TopSpeed& g) : m(g) {}

    uint16_t read16(uint32_t a) override
    {
        if (a < 0x20000) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        if (a >= 0x400000 && a < 0x410000) return m.shared_.r16(a - 0x400000);
        if (a == 0x880000) return m.ioc_.read_port_data();
        if (a == 0x880002) return m.ioc_.port;
        if (a >= 0x900000 && a < 0x900400) {
            const uint32_t off = (a - 0x900000) >> 1;
            if (off == 0) { m.rng_ = m.rng_ * 1103515245u + 12345u; return uint16_t((m.rng_ >> 16) & 0xff); }
            if (off == 0x101) return 0x55; // motor CPU status
            return 0;
        }
        return 0;
    }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = read16(a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override
    {
        if (a < 0x20000) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        return read16(a);
    }
    void write16(uint32_t a, uint16_t v) override
    {
        if (a >= 0x400000 && a < 0x410000) { m.shared_.w16(a - 0x400000, v); return; }
        if (a == 0x880000) { m.ioc_.write_port_data(uint8_t(v)); return; }
        if (a == 0x880002) { m.ioc_.port = uint8_t(v); return; }
    }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a >= 0x400000 && a < 0x410000) { m.shared_.w8(a - 0x400000, v); return; }
        if (a == 0x880001) { m.ioc_.write_port_data(v); return; }
        if (a == 0x880003) { m.ioc_.port = v; return; }
    }
};

// ---------------------------------------------------------------------------

TopSpeed::TopSpeed(bool full_throttle) : fullthrl_(full_throttle)
{
    info_.id = full_throttle ? "fullthrl" : "topspeed";
    info_.title = full_throttle ? "Full Throttle (Japan)" : "Top Speed (World)";
    info_.year = "1987";
    info_.maker = "Taito";
    info_.native_width = SCREEN_W;
    info_.native_height = SCREEN_H;
    info_.refresh = FPS;
}

TopSpeed::~TopSpeed() = default;

bool TopSpeed::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    if (fullthrl_) {
        // clone: the shared ROMs live in the parent set next to it
        const auto parent = std::filesystem::path(rom_path).parent_path() / "topspeed.zip";
        std::string perr;
        if (std::filesystem::exists(parent)) roms_.add(parent.string(), perr);
    }
    if (!roms_.build(fullthrl_ ? fullthrl_regions() : topspeed_regions(), err)) {
        if (fullthrl_) err += "\n(Full Throttle also needs topspeed.zip in the same folder.)";
        return false;
    }
    rom_a_ = roms_.region("maincpu");
    rom_b_ = roms_.region("sub");
    const auto& g1 = roms_.region("gfx1");
    const auto& g2 = roms_.region("gfx2");
    gfx_scr_ = decode_gfx(charlayout, g1.data(), g1.size());
    gfx_obj_ = decode_gfx(tile16x8_layout, g2.data(), g2.size());
    VP_INFO("%s: decoded %d SCR tiles, %d OBJ tiles", info_.id.c_str(), gfx_scr_.count, gfx_obj_.count);
    scn1_.set_gfx(&gfx_scr_);
    scn2_.set_gfx(&gfx_scr_);

    bus_a_ = std::make_unique<BusA>(*this);
    bus_b_ = std::make_unique<BusB>(*this);
    cpu_a_ = std::make_unique<M68000>(*bus_a_, "maincpu");
    cpu_b_ = std::make_unique<M68000>(*bus_b_, "sub");
    sound_.attach(&roms_.region("audiocpu"), &roms_.region("adpcm"), &syt_);
    reset();
    return true;
}

void TopSpeed::reset()
{
    shared_.clear(); ram_a_.clear(); palram_.clear(); spriteram_.clear(); spritemap_.clear();
    for (auto& p : pal_rgba_) p = 0xff000000u;
    scn1_.reset(); scn2_.reset(); syt_.reset();
    sound_.reset();
    ioc_ = taitoz::TaitoIOC{};
    cpua_ctrl_ = 0xff;
    cpu_a_->reset();
    cpu_b_->reset();
    cpu_b_->set_halted(false);
}

void TopSpeed::cpua_ctrl_w(uint16_t v)
{
    if ((v & 0xff00) && ((v & 0xff) == 0)) v >>= 8;
    cpua_ctrl_ = v;
    const bool hold = !(v & 1); // bit 0 releases CPU B
    if (cpu_b_->halted() && !hold) cpu_b_->reset();
    cpu_b_->set_halted(hold);
    if (cpu_a_.get() == M68000::active()) cpu_a_->end_timeslice();
}

void TopSpeed::apply_inputs(const Inputs& in)
{
    auto& p = ioc_.port_in;
    uint8_t dswa = 0xff;                 // deluxe cockpit (pedal bits active high), 1 coin 1 credit
    if (in.test) dswa &= ~0x08;          // service mode switch
    p[0] = dswa;
    p[1] = 0xff;                         // normal difficulty, 60 s, 3 nitros
    uint8_t in0 = 0x13;                  // coins and pedals active high
    if (in.coin1) in0 |= 0x08;
    if (in.coin2) in0 |= 0x04;
    if (in.service) in0 &= ~0x10;
    if (in.brake > 0.5f) in0 |= 0x80;
    p[2] = in0;
    uint8_t in1 = 0x0f;
    if (in.turbo) in1 &= ~0x01;          // nitro
    if (in.start1) in1 &= ~0x08;
    if (!in.gear_high) in1 |= 0x10;      // set = low gear (as Chase H.Q. / Continental Circus)
    if (in.accel > 0.5f) in1 |= 0x80;
    p[3] = in1;
    p[7] = 0xff;
    // steering, ports 0x0c/0x0d: signed 16 bit, -0x80 full left .. +0x7f full right
    const int steer = std::clamp(int(std::lround(in.steer * 127.0f)), -128, 127);
    p[12] = uint8_t(steer & 0xff);
    p[13] = uint8_t((steer >> 8) & 0xff);
}

void TopSpeed::run_frame(const Inputs& in)
{
    apply_inputs(in);
    cpu_a_->assert_irq(5);
    if (!cpu_b_->halted()) cpu_b_->assert_irq(5);
    const int per_frame = CPU_CLOCK / FPS;
    const int z80_per_frame = topspeed::TopSpeedSound::Z80_CLOCK / FPS;
    int done = 0, zdone = 0;
    bool irq6 = false;
    for (int s = 0; s < SLICES; ++s) {
        const int target = int((int64_t(per_frame) * (s + 1)) / SLICES);
        const int ztarget = int((int64_t(z80_per_frame) * (s + 1)) / SLICES);
        cpu_a_->run(target - done);
        cpu_b_->run(target - done);
        sound_.run(ztarget - zdone);
        done = target;
        zdone = ztarget;
        if (!irq6 && done >= IRQ6_AT) {
            irq6 = true;
            cpu_a_->assert_irq(6);
            if (!cpu_b_->halted()) cpu_b_->assert_irq(6);
        }
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> TopSpeed::save_state() const
{
    StateWriter w;
    w.tag(fullthrl_ ? "VPOINT-FULLTHRL-1" : "VPOINT-TOPSPEED-1");
    w.blob(cpu_a_->save());
    w.blob(cpu_b_->save());
    for (const Mem16* m : {&shared_, &ram_a_, &palram_, &spriteram_, &spritemap_, &scn1_.ram, &scn2_.ram}) w.blob(m->b);
    w.bytes(scn1_.ctrl, sizeof scn1_.ctrl);
    w.bytes(scn2_.ctrl, sizeof scn2_.ctrl);
    ioc_.save(w);
    syt_.save(w);
    w.put(cpua_ctrl_);
    w.put(rng_);
    w.blob(sound_.save());
    return w.data;
}

bool TopSpeed::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect(fullthrl_ ? "VPOINT-FULLTHRL-1" : "VPOINT-TOPSPEED-1");
    if (!r.ok) return false;
    std::vector<uint8_t> a, b, snd;
    r.blob(a);
    r.blob(b);
    std::vector<std::vector<uint8_t>> mems(7);
    for (auto& m : mems) r.blob(m);
    if (!r.ok) return false;
    Mem16* dst[] = {&shared_, &ram_a_, &palram_, &spriteram_, &spritemap_, &scn1_.ram, &scn2_.ram};
    for (int i = 0; i < 7; ++i) if (mems[size_t(i)].size() != dst[i]->b.size()) return false;
    r.bytes(scn1_.ctrl, sizeof scn1_.ctrl);
    r.bytes(scn2_.ctrl, sizeof scn2_.ctrl);
    ioc_.load(r);
    syt_.load(r);
    r.get(cpua_ctrl_);
    r.get(rng_);
    r.blob(snd);
    if (!r.ok || !cpu_a_->load(a) || !cpu_b_->load(b) || !sound_.load(snd)) return false;
    for (int i = 0; i < 7; ++i) dst[i]->b = mems[size_t(i)];
    for (uint32_t i = 0; i < 0x2000; ++i) pal_rgba_[i] = pal_conv(palram_.w(i));
    return true;
}

// ---------------------------------------------------------------------------
// Debugging
// ---------------------------------------------------------------------------
void TopSpeed::dump_sprites(FILE* f) const
{
    for (int i = 0; i < 0x2c0 / 8; ++i) {
        const uint16_t w0 = spriteram_.w(size_t(i) * 4), w1 = spriteram_.w(size_t(i) * 4 + 1);
        const uint16_t w2 = spriteram_.w(size_t(i) * 4 + 2), w3 = spriteram_.w(size_t(i) * 4 + 3);
        if ((w0 & 0x1ff) == 0x180) continue;
        const int zoomy = w0 >> 9;
        int y = (w0 & 0x1ff) + 3 + (128 - (zoomy + 1));
        int x = w2 & 0x1ff;
        if (x > 0x140) x -= 0x200;
        if (y > 0x140) y -= 0x200;
        std::fprintf(f, "  spr %3d tile %03x zx %02x zy %02x x %4d y %4d bottom %4d pri %d col %02x\n", i, w3 & 0xff, w1 & 0x7f,
                     zoomy, x, y - FIRST_ROW, y + zoomy + 1 - FIRST_ROW, w2 >> 15, w3 >> 8);
    }
}

int TopSpeed::sprite_content_bottom(int i) const
{
    const uint16_t w0 = spriteram_.w(size_t(i) * 4), w1 = spriteram_.w(size_t(i) * 4 + 1), w3 = spriteram_.w(size_t(i) * 4 + 3);
    if ((w0 & 0x1ff) == 0x180) return -1;
    const int zoomy = ((w0 & 0xfe00) >> 9) + 1;
    int y = (w0 & 0x1ff) + 3 + (128 - zoomy);
    if (y > 0x140) y -= 0x200;
    const bool flipy = (w1 & 0x8000) != 0;
    const uint32_t map_offset = uint32_t(w3 & 0xff) << 7;
    int bottom = -1; // in 128-line sprite space
    for (int j = 0; j < 16; ++j)
        for (int k = 0; k < 8; ++k) {
            const uint16_t code = spritemap_.w((map_offset + uint32_t(j * 8 + k)) & 0x7fff);
            if (code & 0x8000) continue;
            const uint8_t* t = gfx_obj_.tile(code % uint32_t(gfx_obj_.count));
            for (int r = 7; r >= 0; --r) {
                bool any = false;
                for (int x = 0; x < 16; ++x) any |= t[r * 16 + x] != 0;
                if (any) { const int jj = flipy ? 15 - j : j; const int rr = flipy ? 7 - r : r; bottom = std::max(bottom, jj * 8 + rr + 1); break; }
            }
        }
    if (bottom < 0) return -1;
    return y + (bottom * zoomy) / 128 - FIRST_ROW;
}

void TopSpeed::dump_road(FILE* f) const
{
    std::fprintf(f, "player car (sprite 0) content bottom: line %d\n", sprite_content_bottom(0));
    std::fprintf(f, "vanishing line %.1f  ", h0_);
    std::fprintf(f, "horizon %d  scn1 scroll x %d/%d y %d/%d  scn2 scroll x %d/%d y %d/%d\n", horizon_,
                 scn1_.scroll_x(0), scn1_.scroll_x(1), scn1_.scroll_y(0), scn1_.scroll_y(1),
                 scn2_.scroll_x(0), scn2_.scroll_x(1), scn2_.scroll_y(0), scn2_.scroll_y(1));
    for (int line = 0; line < SCREEN_H; line += 4) {
        const int y = line + FIRST_ROW;
        int road = 0, l = -1, r = -1;
        for (int x = 0; x < SCREEN_W; ++x) {
            int pv = scn1_.pixel(1, x, y);
            if (pv < 0) pv = scn2_.pixel(0, x, y);
            const int type = pv < 0 ? 0 : (pv & 15);
            if (type >= 1 && type <= 4) { ++road; if (l < 0) l = x; r = x; }
        }
        std::fprintf(f, "  line %3d  road px %3d [%3d..%3d] raster %04x %04x inv %.3f\n", line, road, l, r,
                     ram_a_.w(size_t((y - 2) & 0xff)), ram_a_.w(0x100 + size_t((y - 2) & 0xff)), line_inv_[line]);
    }
}

// ---------------------------------------------------------------------------
// Rendering (MAME VIDEO_UPDATE(topspeed))
// ---------------------------------------------------------------------------
void TopSpeed::analyse_road()
{
    // The road is drawn by two tilemap layers (chip 1 layer 1 over chip 2
    // layer 0). Road pixels have colour types 1-4 (lines, edges, body),
    // 5 is the verge.
    horizon_ = -1;
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int n = 0;
    for (int line = 0; line < SCREEN_H; ++line) {
        const int y = line + FIRST_ROW;
        int w = 0, l = -1, r = -1;
        for (int x = 0; x < SCREEN_W; ++x) {
            int pv = scn1_.pixel(1, x, y);
            if (pv < 0) pv = scn2_.pixel(0, x, y);
            const int type = pv < 0 ? 0 : (pv & 15);
            if (type >= 1 && type <= 4) { ++w; if (l < 0) l = x; r = x; }
        }
        span_l_[line] = float(l);
        span_r_[line] = float(r);
        if (horizon_ < 0) {
            if (w == 0) continue;
            horizon_ = line;
        }
        if (line - horizon_ > 48 || w == 0 || l == 0 || r == SCREEN_W - 1) {
            if (line - horizon_ > 2 && (w == 0 || l == 0 || r == SCREEN_W - 1)) break; // clipped: stop
            continue;
        }
        sx += line; sy += w; sxx += double(line) * line; sxy += double(line) * w; ++n;
    }
    road_active_ = horizon_ >= 0 && horizon_ < SCREEN_H - 30;
    float h0 = float(horizon_);
    if (road_active_ && n >= 3) {
        const double den = n * sxx - sx * sx;
        if (den > 0) {
            const double c = (n * sxy - sx * sy) / den, d = (sy - c * sx) / n;
            if (c > 0.5) h0 = std::clamp(float(-d / c), float(horizon_) - 60.0f, float(horizon_));
        }
    }
    // light smoothing against single-line jitter; scene changes snap
    if (road_active_) {
        if (h0_ < 0 || std::fabs(h0 - h0_) > 6.0f) h0_ = h0;
        else h0_ += (h0 - h0_) * 0.5f;
    } else {
        h0_ = -1.0f;
    }
    const float span = std::max(20.0f, CAR_LINE - h0_);
    for (int line = 0; line < SCREEN_H; ++line)
        line_inv_[line] = (road_active_ && line >= horizon_) ? std::max(0.0f, float(line) - h0_) / span : 0.0f;
}

void TopSpeed::begin_render(const stereo::Settings&)
{
    analyse_road();
    fb_ = Feedback{};
    if (road_active_)
        road_feel(SCREEN_H, SCREEN_W * 0.5f, float(SCREEN_W),
                  [&](int line, float& l, float& r) { l = span_l_[line]; r = span_r_[line]; return l >= 0 && r > l; },
                  [&](int line) { return line_inv_[line]; }, fb_);
}

Feedback TopSpeed::feedback() const
{
    Feedback f = fb_;
    const uint16_t v = shared_.r16(0x4100); // the speedometer (BCD km/h), both versions
    f.speed_kmh = float(((v >> 12) & 15) * 1000 + ((v >> 8) & 15) * 100 + ((v >> 4) & 15) * 10 + (v & 15));
    f.top_kmh = 320.0f;
    return f;
}

std::string TopSpeed::stereo_debug() const
{
    char b[96];
    std::snprintf(b, sizeof b, "road active=%d horizon=%d vanishing=%.1f", road_active_ ? 1 : 0, horizon_, h0_);
    return b;
}

void TopSpeed::draw_sprites(Canvas& c, const stereo::Eye& eye) const
{
    static const uint32_t primasks[2] = {0xff00, 0xfffc};
    const int s = c.scale;
    for (int offs = 0; offs < 0x2c0 / 2; offs += 4) {
        const uint16_t w0 = spriteram_.w(size_t(offs)), w1 = spriteram_.w(size_t(offs) + 1);
        const uint16_t w2 = spriteram_.w(size_t(offs) + 2), w3 = spriteram_.w(size_t(offs) + 3);
        const int tilenum = w3 & 0xff;
        const int color = (w3 & 0xff00) >> 8;
        const int flipx = (w2 & 0x4000) >> 14;
        const int flipy = (w1 & 0x8000) >> 15;
        int x = w2 & 0x1ff;
        int y = w0 & 0x1ff;
        int zoomx = w1 & 0x7f;
        int zoomy = (w0 & 0xfe00) >> 9;
        const int priority = (w2 & 0x8000) >> 15;
        if (y == 0x180) continue; // dead sprite

        const float inv = float(zoomy + 1) / float(CAR_ZOOMY + 1);
        const int shift = eye.shift_px(inv, s);
        const bool ground_rule = !eye.mono() && road_active_;
        const uint32_t map_offset = uint32_t(tilenum) << 7;
        zoomx += 1;
        zoomy += 1;
        y += 3 + (128 - zoomy);
        if (x > 0x140) x -= 0x200;
        if (y > 0x140) y -= 0x200;

        const uint32_t pmask = primasks[priority] | (1u << 31);
        for (int chunk = 0; chunk < 128; ++chunk) {
            const int k = chunk % 8, j = chunk / 8;
            const int px = flipx ? (7 - k) : k;
            const int py = flipy ? (15 - j) : j;
            const uint16_t code = spritemap_.w((map_offset + uint32_t((py << 3) + px)) & 0x7fff);
            if (code & 0x8000) continue;
            const int curx = x + (k * zoomx) / 8;
            const int cury = y + (j * zoomy) / 16;
            const int zx = x + ((k + 1) * zoomx) / 8 - curx;
            const int zy = y + ((j + 1) * zoomy) / 16 - cury;
            if (zx <= 0 || zy <= 0) continue;
            const uint32_t tcode = code % uint32_t(gfx_obj_.count);
            if (gfx_obj_.empty[tcode]) continue;
            const uint8_t* tile = gfx_obj_.tile(tcode);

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
                // ground rule: rows below where an object meets the road take the road's depth
                const int line = (Y0 + yy) / s;
                const float row_inv = ground_rule ? std::max(inv, line_inv_[std::clamp(line, 0, SCREEN_H - 1)]) : inv;
                const int RX0 = X0n + ((row_inv == inv) ? shift : eye.shift_px(row_inv, s));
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

void TopSpeed::render(const RenderOptions& opt, Image& out)
{
    Canvas& c = canvas_[opt.eye.sign > 0 ? 1 : 0];
    c.setup(SCREEN_W, SCREEN_H, FIRST_ROW, std::clamp(opt.scale, 1, 16));
    const stereo::Eye e = road_active_ ? opt.eye : stereo::Eye{};
    const int s = c.scale;
    c.clear(0);

    // raster colour control: 0x800000 (chip 2 road) and 0x800200 (chip 1 road)
    uint16_t raster_a[256], raster_b[256];
    for (int i = 0; i < 256; ++i) { raster_a[i] = ram_a_.w(size_t(i)); raster_b[i] = ram_a_.w(0x100 + size_t(i)); }

    auto road_shift = [&](int y) {
        const int line = std::clamp(y - FIRST_ROW, 0, SCREEN_H - 1);
        return e.shift_px(line_inv_[line], s);
    };
    auto far_shift = [&](int) { return e.shift_px(stereo::INV_FAR, s); };

    // debugging: VP_TS_LAYERS=bitmask (1 backdrop, 2 road A, 4 road B, 8 top layer, 16 sprites)
    static const int layer_mask = [] { const char* e = std::getenv("VP_TS_LAYERS"); return e ? std::atoi(e) : 31; }();
    using DP = topspeed::PC080SN::DrawParams;
    // MAME layer order: chip 2 layer 1 (opaque backdrop), chip 2 layer 0 road,
    // chip 1 layer 1 road, chip 1 layer 0 (text / HUD) on top.
    DP p;
    p = DP{}; p.layer = 1; p.opaque = true; p.pri = 1; p.pri_assign = true;
    if (layer_mask & 1) scn2_.draw(c, p, far_shift);
    p = DP{}; p.layer = 0; p.pri = 2; p.pri_assign = true; p.raster = raster_a;
    if (layer_mask & 2) scn2_.draw(c, p, road_shift);
    p = DP{}; p.layer = 1; p.pri = 4; p.pri_assign = true; p.raster = raster_b;
    if (layer_mask & 4) scn1_.draw(c, p, road_shift);
    p = DP{}; p.layer = 0; p.pri = 8;
    if (layer_mask & 8) scn1_.draw(c, p, [&](int) { return e.shift_px(e.inv_hud, s); });
    if (layer_mask & 16) draw_sprites(c, e);

    out.resize(c.w, c.h);
    for (size_t i = 0; i < out.px.size(); ++i) out.px[i] = pal_rgba_[c.pen[i] & 0x1fff];
}

} // namespace vp
