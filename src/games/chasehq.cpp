#include <array>
#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/chasehq.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>

#include "core/log.h"
#include "video/road_feel.h"

namespace vp {

using taitoz::Mem16;

// ---------------------------------------------------------------------------
// ROM set: MAME 'chasehq' (World). Layout from MAME 0.139u1 taito_z.c.
// ---------------------------------------------------------------------------
static std::vector<RegionSpec> chasehq_regions()
{
    using L = LoadType;
    return {
        {"maincpu", 0x80000, {
            {"b52-130.36", 0x4e7beb46, 0x20000, 0x00000, L::Even16},
            {"b52-136.29", 0x2f414df0, 0x20000, 0x00001, L::Even16},
            {"b52-131.37", 0xaa945d83, 0x20000, 0x40000, L::Even16},
            {"b52-129.30", 0x0eaebc08, 0x20000, 0x40001, L::Even16}}},
        {"sub", 0x20000, {
            {"b52-132.39", 0xa2f54789, 0x10000, 0x00000, L::Even16},
            {"b52-133.55", 0x12232f95, 0x10000, 0x00001, L::Even16}}},
        {"audiocpu", 0x1c000, {
            {"b52-137.51", 0x37abb74a, 0x04000, 0x00000, L::Bytes},
            {"b52-137.51", 0x37abb74a, 0x0c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x80000, {{"b52-29.27", 0x8366d27c, 0x80000, 0, L::Bytes}}},
        {"gfx2", 0x200000, {
            {"b52-34.5", 0x7d8dce36, 0x80000, 0, L::Byte32},
            {"b52-35.7", 0x78eeec0d, 0x80000, 1, L::Byte32},
            {"b52-36.9", 0x61e89e91, 0x80000, 2, L::Byte32},
            {"b52-37.11", 0xf02e47b9, 0x80000, 3, L::Byte32}}},
        {"gfx3", 0x80000, {{"b52-28.4", 0x963bc82b, 0x80000, 0, L::Bytes}}},
        {"gfx4", 0x200000, {
            {"b52-30.4", 0x1b8cc647, 0x80000, 0, L::Byte32},
            {"b52-31.6", 0xf1998e20, 0x80000, 1, L::Byte32},
            {"b52-32.8", 0x8620780c, 0x80000, 2, L::Byte32},
            {"b52-33.10", 0xe6f4b8c4, 0x80000, 3, L::Byte32}}},
        {"user1", 0x80000, {{"b52-38.34", 0x5b5bf7f6, 0x80000, 0, L::Bytes}}},
        {"ymsnd", 0x180000, {
            {"b52-115.71", 0x4e117e93, 0x80000, 0x000000, L::Bytes},
            {"b52-114.72", 0x3a73d6b1, 0x80000, 0x080000, L::Bytes},
            {"b52-113.73", 0x2c6a3a05, 0x80000, 0x100000, L::Bytes}}},
        {"ymsnd.deltat", 0x80000, {{"b52-116.70", 0xad46983c, 0x80000, 0, L::Bytes}}},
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

// Native screen: 320 x 240 visible, MAME bitmap rows 16-255.
static constexpr int SCREEN_W = 320, SCREEN_H = 240, FIRST_ROW = 16;
static constexpr int CPU_CLOCK = 12000000, FPS = 60, SLICES = 256;

// World depth: the game's projection table (ROM 0x54100) scales objects by
// 1 / (relZ + PROJ_Z0). CAR_RELZ is the relZ at which an object is drawn the
// size of the player's car, i.e. the screen plane.
static constexpr float PROJ_Z0 = 934.0f;
static constexpr int HUD_METER_TILE = 0x1d7; // sprite map entry of the pursuit meter
static constexpr float CAR_RELZ = 128.0f; // measured: the player's car is an object at relZ 128

// Road depth from the road graphics row. The road ROM (b52-28) holds three
// blocks of rows, each a road pre-scaled for distance: its width grows
// linearly from an apex row (measured from the ROM):
//   block A  rows   0-483  width 2.00 px/row, apex  -1   (open road)
//   block B  rows 512-639  width 8.03 px/row, apex 512.7 (city)
//   block C  rows 768-895  width 8.06 px/row, apex 767.1 (B's geometry, another texture)
// The rows between blocks are solid filler and carry no distance.
// In play, rows advance per screen line below the horizon at 3.72 (A) and
// 1.02 (B) rows/line, and the projection table puts the car's contact point
// 92.3 lines below the horizon (inverse depth 1).
static constexpr float CAR_LINES = 92.3f;
static float road_row_inv(int g)
{
    if (g < 0) return 0.0f;                                            // no road on this line
    if (g <= 483) return std::max(0.0f, float(g - 16)) / (3.72f * CAR_LINES);
    if (g >= 512 && g <= 639) return std::max(0.0f, float(g - 516)) / (1.02f * CAR_LINES);
    if (g >= 768 && g <= 895) return std::max(0.0f, float(g - 770.4f)) / (1.02f * CAR_LINES);
    return -1.0f;                                                      // filler row: unknown
}

// Fill lines whose row carries no distance: interpolate between known lines,
// or extend from the nearest one at the common rate of 1/92.3 per line.
static void fill_unknown(float* v, int n)
{
    int prev = -1;
    for (int i = 0; i < n; ++i) {
        if (v[i] < 0.0f) continue;
        if (prev >= 0 && i - prev > 1)
            for (int k = prev + 1; k < i; ++k) if (v[k] < 0.0f) v[k] = v[prev] + (v[i] - v[prev]) * float(k - prev) / float(i - prev);
        prev = i;
    }
    int first = -1, last = -1, top = -1;
    for (int i = 0; i < n; ++i) if (v[i] != 0.0f) { if (top < 0) top = i; }
    for (int i = 0; i < n; ++i) if (v[i] > 0.0f) { if (first < 0) first = i; last = i; }
    for (int i = 0; i < n; ++i) {
        if (v[i] >= 0.0f) continue;
        if (first < 0) v[i] = std::max(0.0f, float(i - top)) / CAR_LINES;      // no known line at all
        else if (i < first) v[i] = std::max(0.0f, v[first] - float(first - i) / CAR_LINES);
        else v[i] = v[last] + float(i - last) / CAR_LINES;
    }
}

// Zoom Y of the player's car sprite: the screen plane for zoom-based depth.
// TODO(stereo): measure from the game and replace with world depth tags.
static constexpr int CAR_ZOOMY = 0x7f; // measured: the Porsche is drawn at full zoom (0x7f)

// ---------------------------------------------------------------------------
// CPU A bus
// ---------------------------------------------------------------------------
struct ChaseHQ::BusA : Bus {
    ChaseHQ& m;
    explicit BusA(ChaseHQ& g) : m(g) {}

    uint16_t read16(uint32_t a) override
    {
        if (a < 0x080000) {
            // depth capture: projection table reads (ROM 0x54100, 8 bytes per relZ/16)
            if (a >= 0x53800 && a < 0x58200) m.note_proj_read(a);
            return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        }
        if (a >= 0x100000 && a < 0x108000) return m.ram_a_lo_.r16(a - 0x100000);
        if (a >= 0x108000 && a < 0x10c000) return m.shared_.r16(a - 0x108000);
        if (a >= 0x10c000 && a < 0x110000) return m.ram_a_hi_.r16(a - 0x10c000);
        if (a == 0x400000) return m.ioc_.port >= 8 && m.ioc_.port < 16 ? m.ioc_.port_in[m.ioc_.port] : m.ioc_.read_port_data();
        if (a == 0x400002) return m.ioc_.port;
        if (a == 0x820002) return m.syt_.master_comm_r();
        if (a >= 0xa00000 && a < 0xa00008) return (a & 6) == 2 ? m.pcr_.read_data() : 0xff;
        if (a >= 0xc00000 && a < 0xc10000) return m.scn_.ram.r16(a - 0xc00000);
        if (a >= 0xc20000 && a < 0xc20010) return m.scn_.ctrl_r16(a - 0xc20000);
        if (a >= 0xd00000 && a < 0xd00800) return m.spriteram_.r16(a - 0xd00000);
        if (a >= 0xe00000 && a < 0xe00400) {
            const uint32_t off = (a - 0xe00000) >> 1;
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
        if (a < 0x080000) return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        return read16(a);
    }

    void write16(uint32_t a, uint16_t v) override
    {
        if (a >= 0x100000 && a < 0x108000) { m.on_list_write(a); m.ram_a_lo_.w16(a - 0x100000, v); return; }
        if (a >= 0x108000 && a < 0x10c000) { m.shared_.w16(a - 0x108000, v); return; }
        if (a >= 0x10c000 && a < 0x110000) { m.ram_a_hi_.w16(a - 0x10c000, v); return; }
        if (a == 0x400000) { m.ioc_.write_port_data(uint8_t(v)); return; }
        if (a == 0x400002) { m.ioc_.port = uint8_t(v); return; }
        if (a == 0x800000) { m.cpua_ctrl_w(v); return; }
        if (a == 0x820000) { m.syt_.master_port_w(uint8_t(v)); return; }
        if (a == 0x820002) { m.syt_.master_comm_w(uint8_t(v)); return; }
        if (a == 0xa00000) { m.pcr_.write_addr(v); return; }
        if (a == 0xa00002) { m.pcr_.write_data(v); return; }
        if (a >= 0xc00000 && a < 0xc10000) { m.scn_.ram.w16(a - 0xc00000, v); return; }
        if (a >= 0xc20000 && a < 0xc20010) { m.scn_.ctrl_w16(a - 0xc20000, v); return; }
        if (a >= 0xd00000 && a < 0xd00800) { m.spriteram_.w16(a - 0xd00000, v); return; }
        // 0xe00000 motor CPU writes ignored
    }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a >= 0x100000 && a < 0x108000) { m.on_list_write(a); m.ram_a_lo_.w8(a - 0x100000, v); return; }
        if (a >= 0x108000 && a < 0x10c000) { m.shared_.w8(a - 0x108000, v); return; }
        if (a >= 0x10c000 && a < 0x110000) { m.ram_a_hi_.w8(a - 0x10c000, v); return; }
        if (a >= 0xc00000 && a < 0xc10000) { m.scn_.ram.w8(a - 0xc00000, v); return; }
        if (a >= 0xc20000 && a < 0xc20010) { m.scn_.ctrl_w8(a - 0xc20000, v); return; }
        if (a >= 0xd00000 && a < 0xd00800) { m.spriteram_.w8(a - 0xd00000, v); return; }
        // byte-wide devices sit on the low byte (odd address)
        if (a == 0x400001) { m.ioc_.write_port_data(v); return; }
        if (a == 0x400003) { m.ioc_.port = v; return; }
        if (a == 0x800001) { m.cpua_ctrl_w(v); return; }
        if (a == 0x800000) { m.cpua_ctrl_w(uint16_t(v << 8)); return; }
        if (a == 0x820001) { m.syt_.master_port_w(v); return; }
        if (a == 0x820003) { m.syt_.master_comm_w(v); return; }
        if (a == 0xa00000 || a == 0xa00001 || a == 0xa00002 || a == 0xa00003) {
            // palette chip is word-only; treat byte writes as words on the low byte
            if ((a & ~1u) == 0xa00000) m.pcr_.write_addr(v); else m.pcr_.write_data(v);
            return;
        }
    }
};

// ---------------------------------------------------------------------------
// CPU B bus
// ---------------------------------------------------------------------------
struct ChaseHQ::BusB : Bus {
    ChaseHQ& m;
    explicit BusB(ChaseHQ& g) : m(g) {}

    uint16_t read16(uint32_t a) override
    {
        if (a < 0x020000) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        if (a >= 0x100000 && a < 0x104000) return m.ram_b_.r16(a - 0x100000);
        if (a >= 0x108000 && a < 0x10c000) return m.shared_.r16(a - 0x108000);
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
        if (a < 0x020000) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        return read16(a);
    }
    void write16(uint32_t a, uint16_t v) override
    {
        if (a >= 0x100000 && a < 0x104000) { m.ram_b_.w16(a - 0x100000, v); return; }
        if (a >= 0x108000 && a < 0x10c000) { m.shared_.w16(a - 0x108000, v); return; }
        if (a >= 0x800000 && a < 0x802000) { m.rod_.ram.w16(a - 0x800000, v); return; }
    }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a >= 0x100000 && a < 0x104000) { m.ram_b_.w8(a - 0x100000, v); return; }
        if (a >= 0x108000 && a < 0x10c000) { m.shared_.w8(a - 0x108000, v); return; }
        if (a >= 0x800000 && a < 0x802000) { m.rod_.ram.w8(a - 0x800000, v); return; }
    }
};

// ---------------------------------------------------------------------------

ChaseHQ::ChaseHQ()
{
    info_.id = "chasehq";
    info_.title = "Chase H.Q. (World)";
    info_.year = "1988";
    info_.maker = "Taito";
    info_.native_width = SCREEN_W;
    info_.native_height = SCREEN_H;
    info_.refresh = FPS;
}

ChaseHQ::~ChaseHQ() = default;

bool ChaseHQ::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    if (!roms_.build(chasehq_regions(), err)) return false;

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
    VP_INFO("chasehq: decoded %d SCR tiles, %d + %d OBJ tiles", gfx_scr_.count, gfx_obja_.count, gfx_objb_.count);

    scn_.set_gfx(&gfx_scr_);
    rod_.set_gfx(&road_rom_);

    bus_a_ = std::make_unique<BusA>(*this);
    bus_b_ = std::make_unique<BusB>(*this);
    cpu_a_ = std::make_unique<M68000>(*bus_a_, "maincpu");
    cpu_b_ = std::make_unique<M68000>(*bus_b_, "sub");

    syt_.on_command = [this](uint8_t cmd) { last_sound_ = cmd; };
    install_hooks();
    sound_.attach(&roms_.region("audiocpu"), &roms_.region("ymsnd"), &roms_.region("ymsnd.deltat"), &syt_);

    reset();
    return true;
}

void ChaseHQ::reset()
{
    ram_a_lo_.clear(); ram_a_hi_.clear(); shared_.clear(); ram_b_.clear(); spriteram_.clear();
    scn_.reset(); rod_.reset(); pcr_.reset(); syt_.reset();
    sound_.reset();
    ioc_ = taitoz::TaitoIOC{};
    cpua_ctrl_ = 0xff;
    cpu_a_->reset();
    cpu_b_->reset();
    cpu_b_->set_halted(false);
    road_depth_.reset_calibration();
}

// ---------------------------------------------------------------------------
// Depth capture hooks (CPU A). See docs/FIRST_PASS.md for the code paths.
//   0x040da4 build_sprite_list   start of the per-frame object walk
//   0x040ed6 dispatch jmp        A1 = object, A4 = sprite list pointer (grows down)
//   0x040f5a object_loop_next    handler finished: entries [A4, A4_start) are its sprites
//   0x04013a sprite_list_upload  list (ptr 0x101846, count 0x101844) -> sprite RAM 0..n
// ---------------------------------------------------------------------------
void ChaseHQ::install_hooks()
{
    list_depth_.assign(0x8000 / 8, INT32_MIN);
    // start of the object walk: forget last frame's depths
    cpu_a_->add_hook(0x040da4, [this](M68000&) {
        std::fill(list_depth_.begin(), list_depth_.end(), INT32_MIN);
        pending_obj_ = false;
        have_proj_ = false;
        in_build_ = true;
    });
    // each object dispatch: its own course position, if it keeps one
    cpu_a_->add_hook(0x040ed6, [this](M68000& c) {
        const uint32_t obj = c.reg_a(1) & 0xffffff;
        pending_relz_ = int32_t(ram_a32(obj - 0x8600)) - int32_t(ram_a32(0x101a00));
        // handlers cull outside -0x180..0x8000; other object types keep
        // something else there and are handled by the projection-table tap
        pending_obj_ = pending_relz_ >= -0x180 && pending_relz_ < 0x10000;
        have_proj_ = false;
    });
    cpu_a_->add_hook(0x040f5a, [this](M68000&) { pending_obj_ = false; have_proj_ = false; });
    // upload: list (ptr 0x101846, count 0x101844) -> sprite RAM 0..n
    cpu_a_->add_hook(0x04013a, [this](M68000&) {
        in_build_ = false;
        const uint32_t ptr = ram_a32(0x101846) & 0xffffff;
        const int count = read_shared16(0x101844);
        for (int i = 0; i < 256; ++i) {
            SpriteTag& t = tags_[i];
            t.valid = false;
            if (i >= count) continue;
            const uint32_t a = ptr + uint32_t(i) * 8;
            if (a < 0x100000 || a >= 0x108000) continue;
            const int32_t z = list_depth_[(a - 0x100000) / 8];
            if (z == INT32_MIN) { ++depth_stats.untagged; continue; }
            t.valid = true;
            t.relz = z;
            for (int k = 0; k < 4; ++k) t.w[k] = read_shared16(a + uint32_t(k) * 2);
        }
    });
}

void ChaseHQ::note_list_write(uint32_t addr)
{
    // A sprite entry is being written. Its depth is the projection-table
    // entry this object looked up most recently, or the object's own relZ.
    const size_t slot = (addr - 0x100000) / 8;
    if (have_proj_) { list_depth_[slot] = last_proj_relz_; ++depth_stats.from_table; }
    else if (pending_obj_) { list_depth_[slot] = pending_relz_; ++depth_stats.from_object; }
}

float ChaseHQ::world_inv(int32_t relz) const
{
    const float z = std::max(float(relz), -PROJ_Z0 * 0.75f);
    return (CAR_RELZ + PROJ_Z0) / (z + PROJ_Z0);
}

void ChaseHQ::cpua_ctrl_w(uint16_t v)
{
    if ((v & 0xff00) && ((v & 0xff) == 0)) v >>= 8;
    cpua_ctrl_ = v;
    // bit 0 releases CPU B from reset
    const bool hold = !(v & 1);
    if (cpu_b_->halted() && !hold) cpu_b_->reset();
    cpu_b_->set_halted(hold);
    if (cpu_a_.get() == M68000::active()) cpu_a_->end_timeslice();
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> ChaseHQ::save_state() const
{
    StateWriter w;
    w.tag("VPOINT-CHASEHQ-1");
    w.blob(cpu_a_->save());
    w.blob(cpu_b_->save());
    for (const Mem16* m : {&ram_a_lo_, &ram_a_hi_, &shared_, &ram_b_, &spriteram_, &scn_.ram, &rod_.ram}) w.blob(m->b);
    w.bytes(scn_.ctrl, sizeof scn_.ctrl);
    pcr_.save(w);
    ioc_.save(w);
    syt_.save(w);
    w.put(cpua_ctrl_);
    w.put(rng_);
    w.blob(sound_.save());
    return w.data;
}

bool ChaseHQ::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("VPOINT-CHASEHQ-1");
    if (!r.ok) return false;
    std::vector<uint8_t> a, b, snd;
    r.blob(a);
    r.blob(b);
    std::vector<std::vector<uint8_t>> mems(7);
    for (auto& m : mems) r.blob(m);
    if (!r.ok) return false;
    Mem16* dst[] = {&ram_a_lo_, &ram_a_hi_, &shared_, &ram_b_, &spriteram_, &scn_.ram, &rod_.ram};
    for (int i = 0; i < 7; ++i) if (mems[size_t(i)].size() != dst[i]->b.size()) return false;
    r.bytes(scn_.ctrl, sizeof scn_.ctrl);
    pcr_.load(r);
    ioc_.load(r);
    syt_.load(r);
    r.get(cpua_ctrl_);
    r.get(rng_);
    r.blob(snd);
    if (!r.ok || !cpu_a_->load(a) || !cpu_b_->load(b) || !sound_.load(snd)) return false;
    for (int i = 0; i < 7; ++i) dst[i]->b = mems[size_t(i)];
    for (auto& t : tags_) t.valid = false;
    road_depth_.reset_calibration();
    return true;
}

void ChaseHQ::apply_inputs(const Inputs& in)
{
    auto& p = ioc_.port_in;
    uint8_t dswa = 0xff;
    if (in.test) dswa &= ~0x04;        // service mode switch (active low)
    p[0] = dswa;
    p[1] = 0xff;                       // DSWB defaults: normal difficulty, 60 s, 3 turbos, continues on

    uint8_t in0 = 0xf3;                // coins are active high
    if (in.coin1) in0 |= 0x04;
    if (in.coin2) in0 |= 0x08;
    if (in.service) in0 &= ~0x10;
    if (in.brake > 0.5f) in0 &= ~0x20;
    p[2] = in0;

    // Gear lever: bit 4 set = LOW gear (measured from a standing start:
    // with it set the car reaches 194 km/h in 3 s, with it clear 55 km/h).
    uint8_t in1 = 0xef;
    if (in.turbo) in1 &= ~0x01;
    if (in.start1) in1 &= ~0x08;
    if (!in.gear_high) in1 |= 0x10;
    if (in.accel > 0.5f) in1 &= ~0x20;
    p[3] = in1;

    p[7] = 0xff;
    for (int i = 8; i < 12; ++i) p[i] = 0xff;
    const int steer = std::clamp(int(std::lround(in.steer * 127.0f)), -128, 127);
    p[12] = uint8_t(steer & 0xff);
    p[13] = uint8_t((steer >> 8) & 0xff);
}

void ChaseHQ::run_frame(const Inputs& in)
{
    apply_inputs(in);
    // VBLANK interrupt (level 4, held until acknowledged) on both CPUs
    cpu_a_->set_irq(4);
    if (!cpu_b_->halted()) cpu_b_->set_irq(4);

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

void ChaseHQ::dump_sprites(FILE* f) const
{
    for (int i = 0; i < 256; ++i) {
        const uint16_t w0 = spriteram_.w(size_t(i) * 4), w1 = spriteram_.w(size_t(i) * 4 + 1);
        const uint16_t w2 = spriteram_.w(size_t(i) * 4 + 2), w3 = spriteram_.w(size_t(i) * 4 + 3);
        if (!(w3 & 0x7ff)) continue;
        int zoomy = w0 >> 9, y = (w0 & 0x1ff) + 7 + (128 - (zoomy + 1));
        int x = w2 & 0x1ff;
        if (x > 0x140) x -= 0x200;
        if (y > 0x140) y -= 0x200;
        const int col = (w1 >> 7) & 0xff;
        const SpriteTag& tg = tags_[i];
        const bool tagged = tg.valid && tg.w[0] == w0 && tg.w[1] == w1 && tg.w[2] == w2 && tg.w[3] == w3;
        if (tagged) std::fprintf(f, "  [relZ %6d]", tg.relz); else std::fprintf(f, "  [  --      ]");
        const uint32_t* pal = pcr_.rgba();
        std::fprintf(f, "  spr %3d tile %03x zx %02x zy %02x x %4d y %4d bottom %4d pri %d col %02x  pal[1..4] %06x %06x %06x %06x\n", i, w3 & 0x7ff,
                     w1 & 0x7f, zoomy, x, y - FIRST_ROW, y + zoomy + 1 - FIRST_ROW, w1 >> 15, col,
                     pal[col * 16 + 1] & 0xffffff, pal[col * 16 + 2] & 0xffffff, pal[col * 16 + 3] & 0xffffff, pal[col * 16 + 4] & 0xffffff);
    }
}

uint16_t ChaseHQ::read_shared16(uint32_t a) const
{
    if (a >= 0x100000 && a < 0x108000) return ram_a_lo_.r16(a - 0x100000);
    if (a >= 0x108000 && a < 0x10c000) return shared_.r16(a - 0x108000);
    if (a >= 0x10c000 && a < 0x110000) return ram_a_hi_.r16(a - 0x10c000);
    return 0;
}

ChaseHQ::Stats ChaseHQ::stats() const
{
    Stats s;
    s.pc_a = cpu_a_->pc();
    s.pc_b = cpu_b_->pc();
    s.cpu_b_running = !cpu_b_->halted();
    s.sound_commands = syt_.commands_seen;
    s.last_sound_command = last_sound_;
    s.game_active = shared_.r16(0x1a);
    s.pc_z80 = sound_.pc();
    s.snd = sound_.counters;
    int used = 0;
    for (int i = 0; i < 256; ++i) if (spriteram_.w(size_t(i) * 4 + 3) & 0x7ff) ++used;
    s.sprites_used = used;
    return s;
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

float ChaseHQ::sprite_inv(int zoomy) const
{
    // Every big sprite is 128 lines tall at full size, so (zoomy + 1) / 128
    // is its scale, and scale is proportional to inverse depth.
    return float(zoomy + 1) / float(CAR_ZOOMY + 1);
}

void ChaseHQ::begin_render(const stereo::Settings& s)
{
    stereo_ = s;
    // Road depth per line straight from the road graphics row: no
    // calibration, so it cannot drift or jump between frames.
    road_depth_.begin(SCREEN_H);
    float va[SCREEN_H], vb[SCREEN_H];
    for (int line = 0; line < SCREEN_H; ++line) {
        int ga, gb;
        rod_.line_gfx(line + FIRST_ROW, road_params_, ga, gb);
        va[line] = road_row_inv(ga);
        vb[line] = road_row_inv(gb);
    }
    fill_unknown(va, SCREEN_H);
    fill_unknown(vb, SCREEN_H);
    for (int line = 0; line < SCREEN_H; ++line) {
        road_depth_.set_line_inv(0, line, va[line]);
        road_depth_.set_line_inv(1, line, vb[line]);
    }
    road_depth_.finish_direct();
    road_feel(SCREEN_H, SCREEN_W * 0.5f, float(SCREEN_W),
              [&](int line, float& l, float& r) { return rod_.line_span(line + FIRST_ROW, road_params_, SCREEN_W, l, r); },
              [&](int line) { return road_depth_.inv(0, line); }, fb_);
}

static float bcd16(uint16_t v) { return float(((v >> 12) & 15) * 1000 + ((v >> 8) & 15) * 100 + ((v >> 4) & 15) * 10 + (v & 15)); }

Feedback ChaseHQ::feedback() const
{
    Feedback f = fb_;
    f.speed_kmh = bcd16(ram_a_lo_.r16(0x400)); // the speedometer value (BCD km/h)
    f.top_kmh = 300.0f;
    return f;
}

std::vector<std::array<float, 3>> ChaseHQ::debug_contacts() const
{
    std::vector<std::array<float, 3>> v;
    for (int i = 0; i < 256; ++i) {
        const uint16_t w0 = spriteram_.w(size_t(i) * 4), w1 = spriteram_.w(size_t(i) * 4 + 1), w3 = spriteram_.w(size_t(i) * 4 + 3);
        const SpriteTag& t = tags_[i];
        if (!(w3 & 0x7ff) || !t.valid || t.w[0] != w0 || t.w[1] != w1 || t.w[3] != w3) continue;
        const int zoomy = w0 >> 9;
        int y = (w0 & 0x1ff) + 7 + (128 - (zoomy + 1));
        if (y > 0x140) y -= 0x200;
        const int bottom = y + zoomy + 1 - FIRST_ROW;
        if (bottom < 0 || bottom >= SCREEN_H) continue;
        v.push_back({float(bottom), world_inv(t.relz), road_depth_.inv(0, bottom)});
    }
    return v;
}

std::string ChaseHQ::stereo_debug() const { return road_depth_.debug(); }

void ChaseHQ::draw_sprites(Canvas& c, const stereo::Eye& eye) const
{
    // MAME chasehq_draw_sprites_16x16 with render scale and per-sprite parallax
    static const uint32_t primasks[2] = {0xf0, 0xfc};
    const uint16_t* spritemap = reinterpret_cast<const uint16_t*>(spritemap_.data()); // little-endian words
    auto map_word = [&](uint32_t i) -> uint16_t {
        const size_t b = size_t(i) * 2;
        return uint16_t(spritemap_[b] | (spritemap_[b + 1] << 8));
    };
    (void)spritemap;
    const int s = c.scale;
    const int y_offs = 7;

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

        const int depth_zoomy = zoomy;
        zoomx += 1;
        zoomy += 1;
        y += y_offs;
        y += (128 - zoomy);
        if (x > 0x140) x -= 0x200;
        if (y > 0x140) y -= 0x200;

        // depth: the object's world relZ when the game logic gave us one for
        // this exact entry, otherwise the sprite's scale
        const SpriteTag& tag = tags_[offs / 4];
        const bool tagged = world_depth_enabled && tag.valid && tag.w[0] == w0 && tag.w[1] == w1 &&
                            tag.w[2] == w2 && tag.w[3] == w3;
        // The pursuit meter at the right edge is the one HUD element drawn
        // with sprites (map entry 0x1d7 at the car's scale): it goes with
        // the HUD, not with the car.
        const bool hud = tilenum == HUD_METER_TILE && !tagged;
        const float inv = hud ? eye.inv_hud : tagged ? world_inv(tag.relz) : sprite_inv(depth_zoomy);
        const int shift = eye.shift_px(inv, s);
        const bool ground_rule = !hud && !eye.mono() && road_depth_.active();

        int cols, map_offset;
        const GfxSet* gfx;
        if ((zoomx - 1) & 0x40)        { cols = 8; map_offset = tilenum << 6; gfx = &gfx_obja_; }
        else if ((zoomx - 1) & 0x20)   { cols = 4; map_offset = (tilenum << 5) + 0x20000; gfx = &gfx_objb_; }
        else                           { cols = 2; map_offset = (tilenum << 4) + 0x30000; gfx = &gfx_objb_; }

        // MAME pdrawgfx: the high bit is implicitly set, so a pixel already
        // drawn by a sprite (priority 31) is never overwritten by a later one.
        // Sprites are drawn nearest first, so the nearest sprite wins.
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

            // output rectangle
            const int X0 = curx * s + shift, W = zx * s;
            const int Y0 = (cury - c.y0) * s, H = zy * s;
            const int xs = std::max(0, -X0), xe = std::min(W, c.w - X0);
            const int ys = std::max(0, -Y0), ye = std::min(H, c.h - Y0);
            if (xs >= xe || ys >= ye) continue;
            const int pen_base = color << 4;
            uint8_t sxtab[16 * 16]; // chunk is at most 16 native px wide, scale <= 16
            const int X0n = curx * s; // unshifted
            const int Wn = W;
            for (int xx = 0; xx < Wn; ++xx) {
                const int sx = (xx * 16) / Wn;
                sxtab[xx] = uint8_t(flipx ? 15 - sx : sx);
            }
            for (int yy = ys; yy < ye; ++yy) {
                int sy = (yy * 16) / H;
                if (flipy) sy = 15 - sy;
                const uint8_t* srow = tile + sy * 16;
                // Ground rule: below the line where the object meets the road,
                // a sprite can only be ground-level detail (shadow, dust, marks),
                // so those rows take the road's depth instead of the object's.
                const int line = (Y0 + yy) / s;
                const float row_inv = ground_rule ? std::max(inv, road_depth_.inv(0, line)) : inv;
                const int rshift = (row_inv == inv) ? shift : eye.shift_px(row_inv, s);
                const int RX0 = X0n + rshift;
                const int rxs = std::max(0, -RX0), rxe = std::min(Wn, c.w - RX0);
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

void ChaseHQ::render(const RenderOptions& opt, Image& out)
{
    // one canvas per eye so both eyes can render concurrently
    Canvas& c = canvas_[opt.eye.sign > 0 ? 1 : 0];
    c.setup(SCREEN_W, SCREEN_H, FIRST_ROW, std::clamp(opt.scale, 1, 16));
    const stereo::Eye& eye = opt.eye;
    const bool flat = !road_depth_.active();
    stereo::Eye e = flat ? stereo::Eye{} : eye;
    const int s = c.scale;

    c.clear(0);
    const int bottom = scn_.bottom_layer();
    // Backdrop layers: the bottom one is the far sky, the other the skyline.
    scn_.draw(bottom, c, true, 0, e.shift_px(stereo::INV_FAR, s));
    scn_.draw(bottom ^ 1, c, false, 1, e.shift_px(stereo::INV_NEAR_BG, s));
    rod_.draw(c, road_params_, [&](int y) {
        const int line = y - FIRST_ROW;
        return e.shift_px(road_depth_.inv(0, line), s);
    });
    scn_.draw(2, c, false, 4, e.shift_px(e.inv_hud, s));
    draw_sprites(c, e);

    // palette lookup
    out.resize(c.w, c.h);
    const uint32_t* pal = pcr_.rgba();
    for (size_t i = 0; i < out.px.size(); ++i) out.px[i] = pal[c.pen[i] & 0xfff];
}

} // namespace vp
