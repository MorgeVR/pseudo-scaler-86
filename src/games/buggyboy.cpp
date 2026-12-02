#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/buggyboy.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "core/log.h"
#include "video/road_feel.h"
#include "core/state.h"
#include "video/canvas.h"

namespace vp {

// ---------------------------------------------------------------------------
// ROM set (MAME 0.139u1 tx1.c, buggyboy)
// ---------------------------------------------------------------------------
static std::vector<RegionSpec> buggyboyjr_regions()
{
    using L = LoadType;
    return {
        {"main_cpu", 0x100000, {
            {"bug1a.214", 0x92797c25, 0x8000, 0x20000, L::Even16}, {"bug4a.175", 0x40ce3930, 0x8000, 0x20001, L::Even16},
            {"bug2s.213", 0xabcc8ad2, 0x8000, 0xf0000, L::Even16}, {"bug5s.174", 0x5e352d8d, 0x8000, 0xf0001, L::Even16}}},
        {"math_cpu", 0x100000, {
            {"bug8s.26", 0xefd66282, 0x2000, 0x04000, L::Even16}, {"bug8s.26", 0xefd66282, 0x2000, 0x08000, L::Even16},
            {"bug8s.26", 0xefd66282, 0x2000, 0x0c000, L::Even16}, {"bug8s.26", 0xefd66282, 0x2000, 0xfc000, L::Even16},
            {"bug7s.25", 0xbd75b5eb, 0x2000, 0x04001, L::Even16}, {"bug7s.25", 0xbd75b5eb, 0x2000, 0x08001, L::Even16},
            {"bug7s.25", 0xbd75b5eb, 0x2000, 0x0c001, L::Even16}, {"bug7s.25", 0xbd75b5eb, 0x2000, 0xfc001, L::Even16}}},
        {"audio_cpu", 0x10000, {{"bug35s.21", 0x65d9af57, 0x4000, 0x0000}}},
        {"char_tiles", 0x8000, {{"bug34s.46", 0x8ea8fec4, 0x4000, 0x0000}, {"bug33s.47", 0x459c2b03, 0x4000, 0x4000}}},
        {"obj_tiles", 0x40000, {
            {"bug26s.147", 0x14033710, 0x8000, 0x00000}, {"bug19s.144", 0x838e0697, 0x8000, 0x08000},
            {"bug28s.146", 0x8b47d227, 0x8000, 0x10000}, {"bug21s.143", 0x876a5666, 0x8000, 0x18000},
            {"bug30s.145", 0x11d8e2a8, 0x8000, 0x20000}, {"bug23s.142", 0x015db5d8, 0x8000, 0x28000}}},
        {"road", 0x4800, {
            {"bug11s.225", 0x771af4e1, 0x4000, 0x0000},
            {"bb3s.195", 0x2ab3d5ff, 0x200, 0x4000}, {"bb4s.193", 0x630f68a4, 0x200, 0x4200},
            {"bb5s.194", 0x65925c9e, 0x200, 0x4400}, {"bb6.224", 0xad43e02a, 0x200, 0x4600}}},
        {"au_data", 0x10000, {
            {"bug9.138", 0x7d84135b, 0x4000, 0x0000, L::Even16}, {"bug10.95", 0xb518dd6f, 0x4000, 0x0001, L::Even16},
            {"bb1.163", 0x0ddbd36d, 0x200, 0x8000, L::Even16}, {"bb2.162", 0x71d47de1, 0x200, 0x8001, L::Even16}}},
        {"obj_map", 0x10000, {{"bug16s.139", 0x1903a9ad, 0x8000, 0x0000}, {"bug17s.140", 0x82cabdd4, 0x8000, 0x8000}}},
        {"obj_luts", 0x10000, {{"bug13.32", 0x53604d7a, 0x2000, 0x0000}, {"bug18s.141", 0x67786327, 0x4000, 0x2000}}},
        {"proms", 0x2000, {
            {"bb10.41", 0xf2368398, 0x100, 0x000}, {"bb11.40", 0xbf77f624, 0x100, 0x100},
            {"bb12.39", 0x10a2e8d1, 0x100, 0x200}, {"bb13.42", 0x40d10dfa, 0x100, 0x300},
            {"bb14.19", 0x0b821e0b, 0x100, 0x400}, {"bb9.190", 0x6fc807d1, 0x800, 0x500},
            {"bb9.162", 0x6fc807d1, 0x800, 0xd00}, {"bb8.31", 0x2330ff4f, 0x100, 0x1600},
            {"bb7.188", 0xb57b609f, 0x100, 0x1500}}},
    };
}

static std::vector<RegionSpec> buggyboy_regions()
{
    using L = LoadType;
    return {
        {"main_cpu", 0x100000, {
            {"bug1a.230", 0x92797c25, 0x8000, 0x20000, L::Even16}, {"bug4a.173", 0x40ce3930, 0x8000, 0x20001, L::Even16},
            {"bug2d.231", 0xf67bd593, 0x4000, 0xf0000, L::Even16}, {"bug5d.174", 0xd0dd6ffc, 0x4000, 0xf0001, L::Even16},
            {"bug3b.232", 0x43cce3f0, 0x4000, 0xf8000, L::Even16}, {"bug6b.175", 0x8f000dfa, 0x4000, 0xf8001, L::Even16}}},
        {"math_cpu", 0x100000, {
            {"bug8a.061", 0x512291cd, 0x2000, 0x04000, L::Even16}, {"bug8a.061", 0x512291cd, 0x2000, 0x08000, L::Even16},
            {"bug8a.061", 0x512291cd, 0x2000, 0x0c000, L::Even16}, {"bug8a.061", 0x512291cd, 0x2000, 0xfc000, L::Even16},
            {"bug7a.060", 0xd24dfdef, 0x2000, 0x04001, L::Even16}, {"bug7a.060", 0xd24dfdef, 0x2000, 0x08001, L::Even16},
            {"bug7a.060", 0xd24dfdef, 0x2000, 0x0c001, L::Even16}, {"bug7a.060", 0xd24dfdef, 0x2000, 0xfc001, L::Even16}}},
        {"audio_cpu", 0x10000, {{"bug35.11", 0x7aa16e9e, 0x4000, 0x0000}}},
        {"char_tiles", 0x8000, {{"bug34a", 0x8c64eb3c, 0x4000, 0x0000}, {"bug33a.168", 0xb500d683, 0x4000, 0x4000}}},
        {"obj_tiles", 0x40000, {
            {"bug26.275", 0xfc6fce64, 0x4000, 0x00000}, {"bug27.245", 0x54b9a9dd, 0x4000, 0x04000},
            {"bug19.274", 0x3392c2ef, 0x4000, 0x08000}, {"bug20.244", 0x9ee4c236, 0x4000, 0x0c000},
            {"bug28.243", 0xfeef6c27, 0x4000, 0x10000}, {"bug29.212", 0xf570e00b, 0x4000, 0x14000},
            {"bug21.242", 0x088fef40, 0x4000, 0x18000}, {"bug22.211", 0x5ec02630, 0x4000, 0x1c000},
            {"bug30.186", 0x5c2ecabf, 0x4000, 0x20000}, {"bug30.186", 0x5c2ecabf, 0x4000, 0x34000},
            {"bug32.158", 0x125461f2, 0x4000, 0x24000}, {"bug32.158", 0x125461f2, 0x4000, 0x30000},
            {"bug23.185", 0xcafb4d4a, 0x4000, 0x28000}, {"bug23.185", 0xcafb4d4a, 0x4000, 0x3c000},
            {"bug25.157", 0x80c4e045, 0x4000, 0x2c000}, {"bug25.157", 0x80c4e045, 0x4000, 0x38000}}},
        {"road", 0x4800, {
            {"bug12.58", 0xbd34d55c, 0x2000, 0x0000}, {"bug11.57", 0xa44d43eb, 0x2000, 0x2000},
            {"bb3.137", 0xad76f3fb, 0x200, 0x4000}, {"bb4.138", 0xe4ca4ea0, 0x200, 0x4200},
            {"bb5.139", 0xe2577a9a, 0x200, 0x4400}, {"bb6.94", 0xad43e02a, 0x200, 0x4600}}},
        {"au_data", 0x10000, {
            {"bug9.170", 0x7d84135b, 0x4000, 0x0000, L::Even16}, {"bug10.171", 0xb518dd6f, 0x4000, 0x0001, L::Even16},
            {"bb1.245", 0x0ddbd36d, 0x200, 0x8000, L::Even16}, {"bb2.220", 0x71d47de1, 0x200, 0x8001, L::Even16}}},
        {"obj_map", 0x10000, {
            {"bug16.210", 0x8b64409e, 0x4000, 0x0000}, {"bug14.209", 0x4e765282, 0x4000, 0x4000},
            {"bug17.182", 0xa5d84df6, 0x4000, 0x8000}, {"bug15.181", 0xd519de10, 0x4000, 0xc000}}},
        {"obj_luts", 0x10000, {{"bug13.124", 0x53604d7a, 0x2000, 0x0000}, {"bug18.156", 0xe58321a6, 0x4000, 0x2000}}},
        {"proms", 0x2000, {
            {"bb10.191", 0xf2368398, 0x100, 0x000}, {"bb11.192", 0xbf77f624, 0x100, 0x100},
            {"bb12.193", 0x10a2e8d1, 0x100, 0x200}, {"bb13.194", 0x40d10dfa, 0x100, 0x300},
            {"bb14.199", 0x0b821e0b, 0x100, 0x400}, {"bb9.271", 0x6fc807d1, 0x800, 0x500},
            {"bb9.238", 0x6fc807d1, 0x800, 0xd00}, {"bb7.16", 0xb57b609f, 0x100, 0x1500},
            {"bb8.152", 0x2330ff4f, 0x100, 0x1600}}},
    };
}

// Timing: 18 MHz / 3 pixel clock, 384 x 289 total (MAME's value), so 54.07 Hz.
static constexpr int HTOTAL = 384, VTOTAL = 289;
static constexpr int CPU_CLOCK = 15000000 / 3;                 // both 8086s
static constexpr double FPS = 6000000.0 / (HTOTAL * VTOTAL);
static constexpr int IRQ_LINE = 239, IRQ_X = 168;              // 6845 cursor = VBLANK interrupt
static constexpr int SLICES_PER_LINE = 4;

// ---------------------------------------------------------------------------
// Main CPU
// ---------------------------------------------------------------------------
struct BuggyBoy::MainBus : Bus86 {
    BuggyBoy& m;
    explicit MainBus(BuggyBoy& g) : m(g) {}

    uint16_t rd16(uint32_t a)
    {
        if (a < 0x04000) return m.main_ram_[a >> 1];
        if (a < 0x05000) return 0xffff;                                         // CRTC
        if (a >= 0x08000 && a < m.vram_end()) return m.vram_[(a - 0x08000) >> 1];
        if (a >= 0x0a000 && a < 0x0b000) return m.rcram_[(a - 0x0a000) >> 1];
        if (a >= 0x0b000 && a < 0x0b002) return m.dsw_;
        if (a >= 0x0f000 && a < 0x0f004) return 0xffff;                         // watchdog
        if (a >= 0x10000 && a < 0x20000) return m.sound_.space_r(uint16_t((a - 0x10000) >> 1));
        if ((a >= 0x20000 && a < 0x30000) || a >= 0xf0000) return uint16_t(m.main_rom_[a] | (m.main_rom_[a + 1] << 8));
        return 0;
    }
    void wr16(uint32_t a, uint16_t v, bool hi_only)
    {
        auto store = [&](uint16_t& w) {
            if (hi_only) w = uint16_t((w & 0x00ff) | (v & 0xff00));
            else w = v;
        };
        if (a < 0x04000) { store(m.main_ram_[a >> 1]); return; }
        if (a >= 0x08000 && a < m.vram_end()) { store(m.vram_[(a - 0x08000) >> 1]); return; }
        if (a >= 0x0a000 && a < 0x0b000) { store(m.rcram_[(a - 0x0a000) >> 1]); return; }
        if (a >= 0x0b000 && a < 0x0b002) { m.sound_.set_halt(!(v & 1)); return; }   // Z80 BUSREQ
        if (a >= 0x0c000 && a < 0x0c002) { m.video_.scolst_w(v); return; }
        if (a >= 0x0d000 && a < 0x0d004) { m.video_.slincs_w(int((a - 0x0d000) >> 1), v); return; }
        if (a >= 0x0e000 && a < 0x0e002) { m.video_.sky_w(v); return; }
        if (a >= 0x0f000 && a < 0x0f004) { m.math_cpu_->set_test(true); return; }   // resume the math CPU
        if (a >= 0x10000 && a < 0x20000) { if (!hi_only) m.sound_.space_w(uint16_t((a - 0x10000) >> 1), uint8_t(v)); return; }
    }

    uint16_t read16(uint32_t a) override { return rd16(a & 0xffffe); }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = rd16(a & 0xffffe);
        return (a & 1) ? uint8_t(w >> 8) : uint8_t(w);
    }
    void write16(uint32_t a, uint16_t v) override { wr16(a & 0xffffe, v, false); }
    void write8(uint32_t a, uint8_t v) override
    {
        const uint32_t w = a & 0xffffe;
        if (a & 1) wr16(w, uint16_t(v << 8), true);
        else {
            // low byte: keep the high byte of RAM words
            if (w < 0x04000) { auto& r = m.main_ram_[w >> 1]; r = uint16_t((r & 0xff00) | v); return; }
            if (w >= 0x08000 && w < m.vram_end()) { auto& r = m.vram_[(w - 0x08000) >> 1]; r = uint16_t((r & 0xff00) | v); return; }
            if (w >= 0x0a000 && w < 0x0b000) { auto& r = m.rcram_[(w - 0x0a000) >> 1]; r = uint16_t((r & 0xff00) | v); return; }
            wr16(w, v, false);
        }
    }
};

// ---------------------------------------------------------------------------
// Math CPU
// ---------------------------------------------------------------------------
struct BuggyBoy::MathBus : Bus86 {
    BuggyBoy& m;
    explicit MathBus(BuggyBoy& g) : m(g) {}

    uint16_t rom(uint32_t a) const { return uint16_t(m.math_rom_[a] | (m.math_rom_[a + 1] << 8)); }
    uint16_t rd16(uint32_t a)
    {
        if (a < 0x00800) return m.math_ram_[a >> 1];
        if (a < 0x01000) return m.math_.spcs_ram_r(a - 0x00800);
        if (a < 0x02000) return m.rcram_[(a - 0x01000) >> 1];
        if (a >= 0x02000 && a < 0x02300) return m.objram_[(a - 0x02000) >> 1];
        if (a >= 0x03000 && a < 0x04000) return m.math_.math_r(a - 0x03000);
        if (a >= 0x04000 && a < 0x05000) return rom(a);
        if (a >= 0x05000 && a < 0x08000) return m.math_.spcs_rom_r(a - 0x05000);
        if ((a >= 0x08000 && a < 0x10000) || a >= 0xfc000) return rom(a);
        return 0;
    }
    void wr16(uint32_t a, uint16_t v, uint16_t mask)
    {
        auto store = [&](uint16_t& w) { w = uint16_t((w & ~mask) | (v & mask)); };
        if (a < 0x00800) { store(m.math_ram_[a >> 1]); return; }
        if (a < 0x01000) { store(m.math_ram_[(a - 0x00800) >> 1]); return; }  // SPCS RAM aliases math RAM
        if (a < 0x02000) { store(m.rcram_[(a - 0x01000) >> 1]); return; }
        if (a >= 0x02000 && a < 0x02300) { store(m.objram_[(a - 0x02000) >> 1]); return; }
        if (a >= 0x02400 && a < 0x02500) {
            const uint32_t off = a - 0x02400;
            m.video_.gas_w(off, v);
            if (m.video_.gas_clears_test(off)) { m.math_cpu_->set_test(false); m.math_cpu_->end_timeslice(); }
            return;
        }
        if (a >= 0x03000 && a < 0x04000) { m.math_.math_w(a - 0x03000, v); return; }
    }
    uint16_t read16(uint32_t a) override { return rd16(a & 0xffffe); }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = rd16(a & 0xffffe);
        return (a & 1) ? uint8_t(w >> 8) : uint8_t(w);
    }
    void write16(uint32_t a, uint16_t v) override { wr16(a & 0xffffe, v, 0xffff); }
    void write8(uint32_t a, uint8_t v) override
    {
        if (a & 1) wr16(a & 0xffffe, uint16_t(v << 8), 0xff00);
        else wr16(a, v, 0x00ff);
    }
};

// ---------------------------------------------------------------------------

BuggyBoy::BuggyBoy(bool junior) : junior_(junior), sound_(junior)
{
    info_.id = junior ? "buggyboyjr" : "buggyboy";
    info_.title = junior ? "Buggy Boy Junior (1 screen)" : "Buggy Boy (3 screens)";
    info_.year = junior ? "1986" : "1985";
    info_.maker = "Tatsumi";
    video_.set_junior(junior);
    info_.native_width = video_.width();
    info_.native_height = tatsumi::BBVideo::H;
    info_.refresh = FPS;
    info_.aspect = junior ? 4.0 / 3.0 : 3.0 * 4.0 / 3.0;
}

BuggyBoy::~BuggyBoy() = default;

bool BuggyBoy::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    if (junior_) {
        // clone of buggyboy: shared chips may live in the parent zip
        const auto parent = std::filesystem::path(rom_path).parent_path() / "buggyboy.zip";
        std::string perr;
        if (std::filesystem::exists(parent)) roms_.add(parent.string(), perr);
    }
    if (!roms_.build(junior_ ? buggyboyjr_regions() : buggyboy_regions(), err)) return false;
    main_rom_ = roms_.region("main_cpu");
    math_rom_ = roms_.region("math_cpu");
    tatsumi::BBVideo::Regions r;
    r.road = &roms_.region("road");
    r.proms = &roms_.region("proms");
    r.obj_luts = &roms_.region("obj_luts");
    r.obj_map = &roms_.region("obj_map");
    r.obj_tiles = &roms_.region("obj_tiles");
    r.char_tiles = &roms_.region("char_tiles");
    video_.attach(r);
    math_.attach(&roms_.region("au_data"), &math_rom_, math_ram_.data());
    sound_.attach(&roms_.region("audio_cpu"));
    main_bus_ = std::make_unique<MainBus>(*this);
    math_bus_ = std::make_unique<MathBus>(*this);
    main_cpu_ = std::make_unique<I8086>(*main_bus_);
    math_cpu_ = std::make_unique<I8086>(*math_bus_);
    // default DIP switches (MAME defaults): English, time rank B, game rank B,
    // 1 coin 1 credit; bit 0 is the TS line
    dsw_ = 0x0f5f & 0xfffe;
    reset();
    return true;
}

void BuggyBoy::reset()
{
    std::fill(main_ram_.begin(), main_ram_.end(), 0);
    std::fill(vram_.begin(), vram_.end(), 0);
    std::fill(rcram_.begin(), rcram_.end(), 0);
    std::fill(math_ram_.begin(), math_ram_.end(), 0);
    std::fill(objram_.begin(), objram_.end(), 0);
    math_.reset();
    video_.reset();
    sound_.reset();
    main_cpu_->reset();
    math_cpu_->reset();
    wheel_ = accel_ = brake_ = 0.0f;
}

void BuggyBoy::apply_inputs(const Inputs& in)
{
    // The wheel and both pedals are incremental: the sound CPU sees 4-bit
    // counters and accumulates the signed change of each read (pedals clamp
    // at 0..0x15). So feed counters that move toward the wanted position by
    // less than half the counter range per frame.
    auto follow = [](float& pos, float target, float max_step) {
        pos += std::clamp(target - pos, -max_step, max_step);
    };
    // the game integrates the wheel counts into its own angle, clamped at +-55:
    // full deflection = full lock, so the two never drift apart
    follow(wheel_, in.steer * 55.0f, 6.0f);
    follow(accel_, in.accel * 22.0f, 5.0f);
    follow(brake_, in.brake * 22.0f, 5.0f);
    auto nib = [](float p) { return uint8_t(int(std::lround(p)) & 0xf); };
    auto& si = sound_.in;
    si.steer = nib(wheel_);
    si.accel = nib(accel_);
    si.brake = nib(brake_);
    uint8_t a = 0;
    if (in.coin1) a |= 0x01;
    if (in.coin2) a |= 0x02;
    if (in.service) a |= 0x04;
    if (!in.gear_high) a |= 0x40;  // set = low gear (quick start, 160 km/h top)
    if (in.test) a |= 0x80;
    si.ppi_a = a;
    si.ppi_c = 0x80; // Buggy Boy / Tatsumi
    si.ym1_a = a;    // Junior reads the same switches through YM IC19
    si.ym1_b = 0x80;
}

void BuggyBoy::run_frame(const Inputs& in)
{
    apply_inputs(in);
    const int per_line = int(std::lround(double(CPU_CLOCK) / FPS / VTOTAL)); // ~320
    const int z_per_line = int(std::lround(double(tatsumi::BBSound::Z80_CLOCK) / FPS / VTOTAL)); // ~240
    for (int line = 0; line < VTOTAL; ++line) {
        for (int s = 0; s < SLICES_PER_LINE; ++s) {
            const int c = per_line / SLICES_PER_LINE;
            if (line == IRQ_LINE && s == (IRQ_X * SLICES_PER_LINE) / HTOTAL) main_cpu_->set_irq(true, 0xff, true);
            main_cpu_->run(c);
            math_cpu_->run(c);
            sound_.run(z_per_line / SLICES_PER_LINE);
        }
        if (line == IRQ_LINE) {
            // end of the visible area: the beam has drawn this frame
            video_.frame_update(rcram_.data());
            snap_vram_ = vram_;
            snap_obj_ = objram_;
            sky_ = video_.sky();
            std::copy(video_.road(), video_.road() + rod_.size(), rod_.begin());
            video_.draw_chars(snap_vram_.data(), chr_.data());
        }
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> BuggyBoy::save_state() const
{
    StateWriter w;
    w.tag(junior_ ? "VPOINT-BUGGYBOYJR-1" : "VPOINT-BUGGYBOY-1");
    w.blob(main_cpu_->save());
    w.blob(math_cpu_->save());
    auto put16 = [&](const std::vector<uint16_t>& v) { w.bytes(v.data(), v.size() * 2); };
    put16(main_ram_); put16(vram_); put16(rcram_); put16(math_ram_); put16(objram_);
    math_.save(w);
    video_.save(w);
    w.blob(sound_.save());
    w.put(wheel_); w.put(accel_); w.put(brake_);
    put16(snap_vram_); put16(snap_obj_);
    w.blob(rod_); w.blob(chr_);
    w.put(sky_);
    return w.data;
}

bool BuggyBoy::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect(junior_ ? "VPOINT-BUGGYBOYJR-1" : "VPOINT-BUGGYBOY-1");
    if (!r.ok) return false;
    std::vector<uint8_t> a, b, snd;
    r.blob(a);
    r.blob(b);
    auto get16 = [&](std::vector<uint16_t>& v) { r.bytes(v.data(), v.size() * 2); };
    get16(main_ram_); get16(vram_); get16(rcram_); get16(math_ram_); get16(objram_);
    math_.load(r);
    video_.load(r);
    r.blob(snd);
    r.get(wheel_); r.get(accel_); r.get(brake_);
    get16(snap_vram_); get16(snap_obj_);
    r.blob(rod_); r.blob(chr_);
    r.get(sky_);
    if (!r.ok || !main_cpu_->load(a) || !math_cpu_->load(b) || !sound_.load(snd)) return false;
    return true;
}

// ---------------------------------------------------------------------------
// Debugging
// ---------------------------------------------------------------------------
void BuggyBoy::dump_sprites(FILE* f) const
{
    std::vector<tatsumi::BBObjInfo> objs;
    video_.list_objects(snap_obj_.data(), objs);
    for (auto& o : objs)
        std::fprintf(f, "  obj %2d code %02x x %4d y %3d bottom %3d xs %02x ys %04x dy %04x inv %.3f road@bottom %.3f\n", o.index,
                     o.code, o.x, o.y, o.bottom, o.x_scale, o.y_scale, o.y_step, object_inv(o),
                     o.bottom >= 0 ? line_inv_[std::min(o.bottom, H - 1)] : -1.0f);
}

void BuggyBoy::dump_road(FILE* f) const
{
    std::fprintf(f, "horizon %d active %d\n", horizon_, road_active_ ? 1 : 0);
    for (int y = 0; y < H; y += 4) {
        int n = 0, l = -1, rr = -1;
        const uint8_t* row = rod_.data() + size_t(y) * video_.width();
        for (int x = 0; x < video_.width(); ++x)
            if (row[x] & 0x40) { ++n; if (l < 0) l = x; rr = x; }
        std::fprintf(f, "  line %3d road px %3d [%3d..%3d] inv %.3f\n", y, n, l, rr, line_inv_[y]);
    }
}

// ---------------------------------------------------------------------------
// Depth and rendering
// ---------------------------------------------------------------------------
// Depth model. Object zoom is linear in inverse distance (0x80 = 1:1), and
// objects standing on the road obey  base_line = H0 + SPAN * zoom/128  with
// SPAN = 66 lines for the whole game (the camera height is fixed); H0 is the
// vanishing line, about 100 on level ground, and moves with jumps and hills.
// The player's buggy (drawn 1:1 at the bottom) touches the road on line
// CAR_LINE, so it sits at zoom (CAR_LINE - 100.3) / 66 = 1.95 in those
// units: everything is divided by that so the buggy is the screen plane.
static constexpr float SPAN = 66.0f, H0_LEVEL = 100.3f, CAR_LINE = 229.0f;
static constexpr float CAR_ZOOM = (CAR_LINE - H0_LEVEL) / SPAN;

static bool is_player_part(const tatsumi::BBObjInfo& o)
{
    // the player's buggy and the dust / splash drawn with it
    return o.x_scale == 0x80 && o.bottom >= 175;
}

float BuggyBoy::object_inv(const tatsumi::BBObjInfo& o) const
{
    if (is_player_part(o)) return 1.0f;
    return (float(o.x_scale) / 128.0f) / CAR_ZOOM;
}

void BuggyBoy::analyse_depth()
{
    // the road layer tells whether a 3D scene is on screen
    horizon_ = -1;
    for (int y = 0; y < H; ++y) {
        const uint8_t* row = rod_.data() + size_t(y) * video_.width();
        int n = 0;
        for (int x = 0; x < video_.width(); x += 4) n += (row[x] & 0x40) ? 1 : 0;
        if (n > 4) { horizon_ = y; break; }
    }
    road_active_ = horizon_ >= 0 && horizon_ < H - 40;

    // vanishing line from the objects standing on the road (robust median)
    std::vector<tatsumi::BBObjInfo> objs;
    video_.list_objects(snap_obj_.data(), objs);
    std::vector<float> est;
    for (const auto& o : objs) {
        if (is_player_part(o) || o.bottom < 0 || o.bottom >= 225 || o.bottom <= horizon_) continue;
        const float zoom = float(o.x_scale) / 128.0f;
        if (zoom > 1.6f) continue;
        est.push_back(float(o.bottom) - SPAN * zoom);
    }
    float h0 = h0_ > 0 ? h0_ : H0_LEVEL;
    if (est.size() >= 3) {
        std::nth_element(est.begin(), est.begin() + long(est.size() / 2), est.end());
        h0 = std::clamp(est[est.size() / 2], 40.0f, 200.0f);
    }
    if (!road_active_) h0 = H0_LEVEL;
    if (h0_ < 0 || std::fabs(h0 - h0_) > 12.0f) h0_ = h0;
    else h0_ += (h0 - h0_) * 0.3f;
    for (int y = 0; y < H; ++y)
        line_inv_[y] = road_active_ ? std::max(0.0f, (float(y) - h0_) / SPAN) / CAR_ZOOM : 0.0f;
}

void BuggyBoy::begin_render(const stereo::Settings&)
{
    analyse_depth();
    fb_ = Feedback{};
    if (!road_active_) return;
    const int w = int(video_.width());
    road_feel(H, float(w) * 0.5f, float(w),
              [&](int line, float& l, float& r) {
                  const uint8_t* row = rod_.data() + size_t(line) * size_t(w);
                  // tarmac / dirt: road layer pixels that are not grass green
                  return longest_run(w, [&](int x) {
                      if (!row[x]) return false;
                      const uint32_t p = video_.road_rgb(row[x]);
                      const int R = p & 0xff, G = (p >> 8) & 0xff, B = (p >> 16) & 0xff;
                      return !(G > R + 30 && G > B + 30);
                  }, l, r);
              },
              [&](int line) { return line_inv_[line]; }, fb_);
}

Feedback BuggyBoy::feedback() const
{
    Feedback f = fb_;
    f.speed_kmh = float(main_ram_[0x524 >> 1]); // as on the speedometer (Buggy Boy and Junior)
    f.top_kmh = 300.0f;
    return f;
}

std::string BuggyBoy::stereo_debug() const
{
    char b[96];
    std::snprintf(b, sizeof b, "road active=%d horizon=%d vanishing=%.1f", road_active_ ? 1 : 0, horizon_, h0_);
    return b;
}

namespace {
struct ObjSplat : tatsumi::BBObjSink {
    uint8_t* buf; int W, Hh, s;
    const stereo::Eye* eye;
    const BuggyBoy* g;
    const std::vector<float>* inv_of = nullptr; // by object slot
    int shift = 0;
    void begin_object(const tatsumi::BBObjInfo& o) override
    {
        const size_t i = size_t(o.index);
        shift = eye->shift_px(i < inv_of->size() ? (*inv_of)[i] : 1.0f, s);
    }
    void pixel(int x, int y, uint8_t v) override
    {
        const int X0 = x * s + shift, Y0 = y * s;
        for (int yy = 0; yy < s; ++yy) {
            uint8_t* row = buf + size_t(Y0 + yy) * W;
            for (int xx = 0; xx < s; ++xx) {
                const int X = X0 + xx;
                if (X >= 0 && X < W) row[X] = v;
            }
        }
    }
};
} // namespace

void BuggyBoy::render(const RenderOptions& opt, Image& out)
{
    using V = tatsumi::BBVideo;
    const int s = std::clamp(opt.scale, 1, 8);
    const stereo::Eye e = road_active_ ? opt.eye : stereo::Eye{};
    const int VW = video_.width();
    const int OW = VW * s, OH = V::H * s;
    auto& ob = obj_buf_[opt.eye.sign > 0 ? 1 : 0];
    ob.assign(size_t(OW) * OH, 0);

    ObjSplat sp;
    sp.buf = ob.data(); sp.W = OW; sp.Hh = OH; sp.s = s; sp.eye = &e; sp.g = this;
    std::vector<tatsumi::BBObjInfo> objs;
    video_.list_objects(snap_obj_.data(), objs);
    std::vector<float> inv(0x180 / 8, 1.0f);
    for (const auto& o : objs) inv[size_t(o.index)] = object_inv(o);
    sp.inv_of = &inv;
    video_.draw_objects(snap_obj_.data(), sp);

    // character rows: the scrolling backdrop band sits far away, the rest
    // (HUD, text) at the HUD depth
    const uint32_t scroll_y = (snap_vram_[junior_ ? 0x7ff : 0xfff] >> 10) & 0x3f;
    out.resize(OW, OH);
    std::vector<uint8_t> cbuf(static_cast<size_t>(OW)), rbuf(static_cast<size_t>(OW));
    int csh_prev = 1 << 30, rsh_prev = 1 << 30;
    for (int Y = 0; Y < OH; ++Y) {
        const int y = Y / s;
        uint32_t y_offs;
        if (y < 64) y_offs = uint32_t(y);
        else { y_offs = (uint32_t(y) + (scroll_y | 0xc0) + 1) & 0xff; if (y_offs < 64) y_offs |= 0xc0; }
        const bool backdrop = y_offs >= 64 && y_offs < 128;
        const int csh = e.shift_px(backdrop ? stereo::INV_NEAR_BG : e.inv_hud, s);
        const int rsh = e.shift_px(line_inv_[y], s);
        const uint8_t* crow = chr_.data() + size_t(y) * size_t(VW);
        const uint8_t* rrow = rod_.data() + size_t(y) * size_t(VW);
        const uint8_t* orow = ob.data() + size_t(Y) * OW;
        uint32_t* dst = out.row(Y);
        // expand the shifted native rows to output resolution, repeating the
        // outermost columns so shifted layers leave no gaps
        auto expand = [&](const uint8_t* src, int sh, std::vector<uint8_t>& dstv) {
            for (int X = 0; X < OW; ++X) dstv[size_t(X)] = src[std::clamp(floor_div(X - sh, s), 0, VW - 1)];
        };
        if (Y % s == 0 || csh_prev != csh) expand(crow, csh, cbuf);
        if (Y % s == 0 || rsh_prev != rsh) expand(rrow, rsh, rbuf);
        csh_prev = csh; rsh_prev = rsh;
        video_.combine_row(cbuf.data(), rbuf.data(), orow, OW, y, sky_, dst);
    }
}

} // namespace vp
