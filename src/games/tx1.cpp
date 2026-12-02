#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/tx1.h"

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
// ROM sets (MAME 0.139u1 tx1.c: tx1, tx1a)
// ---------------------------------------------------------------------------
// Variants, best first. MAME 0.139's "tx1" set is the Tatsumi rev. C board
// with two object chips undumped; current MAME has them (tx1jc / tx1jb) and
// calls the Atari/Namco/Taito licence "tx1" (0.139: "tx1a").
enum Tx1Variant { TX1_JC, TX1_JB, TX1_ATARI, TX1_JC_INCOMPLETE, TX1_VARIANTS };

static std::vector<RegionSpec> tx1_regions(int variant)
{
    using L = LoadType;
    const bool atari = variant == TX1_ATARI;
    std::vector<RegionSpec> r;
    if (variant == TX1_JB) {
        r.push_back({"main_cpu", 0x100000, {
            {"tx1_1b.ic22", 0x3dadb8fb, 0x4000, 0xf0000, L::Even16}, {"tx1_2b.ic29", 0x6b5a8f23, 0x4000, 0xf0001, L::Even16},
            {"tx1_3b.ic45", 0x3a030996, 0x4000, 0xf8000, L::Even16}, {"tx1_4b.ic54", 0x7aed82ed, 0x4000, 0xf8001, L::Even16}}});
    }
    if (!atari) {
        if (variant != TX1_JB) r.push_back({"main_cpu", 0x100000, {
            {"tx1_1c.ic22", 0xeedcee83, 0x4000, 0xf0000, L::Even16}, {"tx1_2c.ic29", 0x294bf5bf, 0x4000, 0xf0001, L::Even16},
            {"tx1_4c.ic54", 0x15bb8ef2, 0x4000, 0xf8001, L::Even16}, {"tx1_3c.ic45", 0x21a8aa55, 0x4000, 0xf8000, L::Even16}}});
        r.push_back({"char_tiles", 0x8000, {{"tx1_21a.ic204", 0xcd3441ad, 0x4000, 0x0000}, {"tx1_20a.ic174", 0xdbe595fc, 0x4000, 0x4000}}});
        RegionSpec obj{"obj_tiles", 0x10000, {
            {"tx1_16b.ic203", 0x1141c965, 0x4000, 0x0000}, {"tx1_15b.ic173", 0x30d1a8d5, 0x4000, 0x8000},
            {"tx1_17b.ic232", 0x364bb354, 0x4000, 0xc000}}};
        RegionSpec lut{"user3", 0x8000, {{"tx1_12b.ic48", 0x4b3d7956, 0x2000, 0x0000}}};
        if (variant != TX1_JC_INCOMPLETE) { // dumped after MAME 0.139
            obj.loads.push_back({"tx1_18b.ic258", 0x0ad36d68, 0x4000, 0x4000});
            lut.loads.push_back({"tx1_19b.ic281", 0xcb250de6, 0x4000, 0x2000});
        }
        r.push_back(obj);
        r.push_back(lut);
        r.push_back({"obj_map", 0x10000, {{"tx1_14b.ic106", 0x68c63d6e, 0x4000, 0x0000}, {"tx1_13b.ic73", 0xb0c581b2, 0x4000, 0x4000}}});
        r.push_back({"au_data", 0x10000, {
            {"tx1_10b.ic184", 0xacf754e8, 0x4000, 0x0000, L::Even16}, {"tx1_11b.ic185", 0xf89d3e20, 0x4000, 0x0001, L::Even16},
            {"xb02b.ic223", 0x22c77af6, 0x200, 0x8000, L::Even16}, {"xb01b.ic213", 0xf6b8b70b, 0x200, 0x8001, L::Even16}}});
    } else {
        r.push_back({"main_cpu", 0x100000, {
            {"8412-136027-244.22", 0x2e9cefa2, 0x4000, 0xf0000, L::Even16}, {"8412-136027-245.29", 0xade7895c, 0x4000, 0xf0001, L::Even16},
            {"8412-136027-250.54", 0xc8c9368f, 0x4000, 0xf8001, L::Even16}, {"8412-136027-249.45", 0x9bcb82db, 0x4000, 0xf8000, L::Even16}}});
        r.push_back({"char_tiles", 0x8000, {{"8411-136027-156.204", 0x60f3c616, 0x4000, 0x0000}, {"8411-136027-155.174", 0xe59a6b72, 0x4000, 0x4000}}});
        r.push_back({"obj_tiles", 0x10000, {
            {"8411-136027-114.203", 0xfc91328b, 0x4000, 0x0000}, {"8411-136027-116.258", 0x5745f671, 0x4000, 0x4000},
            {"8411-136027-115.173", 0x720e5873, 0x4000, 0x8000}, {"8411-136027-117.232", 0x3c68d0bc, 0x4000, 0xc000}}});
        r.push_back({"obj_map", 0x10000, {{"8411-136027-119.106", 0x88eec0fb, 0x4000, 0x0000}, {"8411-136027-120.73", 0x407cbe65, 0x4000, 0x4000}}});
        r.push_back({"user3", 0x8000, {{"8411-136027-113.48", 0x4b3d7956, 0x2000, 0x0000}, {"8411-136027-118.281", 0xde418dc7, 0x4000, 0x2000}}});
        r.push_back({"au_data", 0x10000, {
            {"8411-136027-153.184", 0xacf754e8, 0x4000, 0x0000, L::Even16}, {"8411-136027-154.185", 0xf89d3e20, 0x4000, 0x0001, L::Even16},
            {"xb02b.ic223", 0x22c77af6, 0x200, 0x8000, L::Even16}, {"xb01b.ic213", 0xf6b8b70b, 0x200, 0x8001, L::Even16}}});
    }
    if (variant == TX1_JB) {
        r.push_back({"math_cpu", 0x100000, {
            {"tx1_9b.ic146", 0xaf677ff4, 0x2000, 0xfc000, L::Even16}, {"tx1_9b.ic146", 0xaf677ff4, 0x2000, 0x04000, L::Even16},
            {"tx1_9b.ic146", 0xaf677ff4, 0x2000, 0x08000, L::Even16}, {"tx1_9b.ic146", 0xaf677ff4, 0x2000, 0x0c000, L::Even16},
            {"tx1_8b.ic132", 0xdd4356f8, 0x2000, 0xfc001, L::Even16}, {"tx1_8b.ic132", 0xdd4356f8, 0x2000, 0x04001, L::Even16},
            {"tx1_8b.ic132", 0xdd4356f8, 0x2000, 0x08001, L::Even16}, {"tx1_8b.ic132", 0xdd4356f8, 0x2000, 0x0c001, L::Even16}}});
        r.push_back({"audio_cpu", 0x10000, {{"tx1_22h.ic9", 0x66376232, 0x2000, 0x0000}}});
    } else {
    r.push_back({"math_cpu", 0x100000, {
        {"tx1_9c.ic146", 0xb65eeea2, 0x2000, 0xfc000, L::Even16}, {"tx1_9c.ic146", 0xb65eeea2, 0x2000, 0x04000, L::Even16},
        {"tx1_9c.ic146", 0xb65eeea2, 0x2000, 0x08000, L::Even16}, {"tx1_9c.ic146", 0xb65eeea2, 0x2000, 0x0c000, L::Even16},
        {"tx1_8c.ic132", 0x0d63dadc, 0x2000, 0xfc001, L::Even16}, {"tx1_8c.ic132", 0x0d63dadc, 0x2000, 0x04001, L::Even16},
        {"tx1_8c.ic132", 0x0d63dadc, 0x2000, 0x08001, L::Even16}, {"tx1_8c.ic132", 0x0d63dadc, 0x2000, 0x0c001, L::Even16}}});
    r.push_back({"audio_cpu", 0x10000, {{"8411-136027-157.11", 0x10ae3075, 0x2000, 0x0000}}});
    }
    r.push_back({"gfx3", 0x6000, {
        {"tx1_5a.ic56", 0x5635b8c1, 0x2000, 0x0000}, {"tx1_6a.ic66", 0x03d83cf8, 0x2000, 0x2000}, {"tx1_7a.ic76", 0xad56013a, 0x2000, 0x4000}}});
    r.push_back({"proms", 0x2000, {
        {"xb05a.ic57", 0x3b387d01, 0x100, 0x000}, {"xb06a.ic58", 0xf6f4d7d9, 0x100, 0x100}, {"xb07a.ic59", 0x824e7532, 0x100, 0x200},
        {"xb05a.ic36", 0x3b387d01, 0x100, 0x300}, {"xb06a.ic37", 0xf6f4d7d9, 0x100, 0x400}, {"xb07a.ic38", 0x824e7532, 0x100, 0x500},
        {"xb08.ic85", 0x5aeef5cc, 0x100, 0x900},
        {atari ? "136027-136.276" : "xb04a.ic276", atari ? 0x7b675b8bu : 0x92bf5533u, 0x200, 0xc00},
        {atari ? "136027-136.277" : "xb04a.ic277", atari ? 0x7b675b8bu : 0x92bf5533u, 0x200, 0xe00},
        {"xb03a.ic25", 0x616a7a85, 0x100, 0x1000},
        {"xb09.ic33", 0xfafb6917, 0x200, 0x1100}, {"xb10.ic40", 0x93deb894, 0x200, 0x1300}, {"xb11.ic49", 0xaa5ed232, 0x200, 0x1500},
        {"xb12.ic50", 0x6b424cea, 0x200, 0x1700}}});
    return r;
}

// Timing: 18 MHz / 3 pixel clock, 384 x 264 total, so 59.19 Hz.
static constexpr int HTOTAL = 384, VTOTAL = 264;
static constexpr int CPU_CLOCK = 15000000 / 3;                 // both 8086s
static constexpr double FPS = 6000000.0 / (HTOTAL * VTOTAL);
static constexpr int IRQ_LINE = 239, IRQ_X = 168;              // 6845 cursor = VBLANK interrupt
static constexpr int SLICES_PER_LINE = 4;

// ---------------------------------------------------------------------------
// Main CPU
// ---------------------------------------------------------------------------
struct TX1::MainBus : Bus86 {
    TX1& m;
    explicit MainBus(TX1& g) : m(g) {}

    // three 4 KB RAM blocks at 0000 / 2000 / 4000, each mirrored once
    static int ram_index(uint32_t a) { return a < 0x06000 ? int(((a >> 13) << 11) | ((a & 0x0fff) >> 1)) : -1; }
    uint16_t rd16(uint32_t a)
    {
        if (const int i = ram_index(a); i >= 0) return m.main_ram_[size_t(i)];
        if (a < 0x07000) return 0xffff;                                         // CRTC
        if (a >= 0x08000 && a < 0x0a000) return m.vram_[(a - 0x08000) >> 1];
        if (a >= 0x0a000 && a < 0x0b000) return m.rcram_[(a - 0x0a000) >> 1];
        if (a >= 0x0b000 && a < 0x0b002) return m.dsw_;
        if (a >= 0x0f000 && a < 0x0f002) return 0xffff;                         // watchdog
        if (a >= 0x10000 && a < 0x20000) return m.sound_.space_r(uint16_t((a - 0x10000) >> 1));
        if (a >= 0xf0000) return uint16_t(m.main_rom_[a] | (m.main_rom_[a + 1] << 8));
        return 0;
    }
    void wr16(uint32_t a, uint16_t v, uint16_t mask)
    {
        auto store = [&](uint16_t& w) { w = uint16_t((w & ~mask) | (v & mask)); };
        if (const int i = ram_index(a); i >= 0) { store(m.main_ram_[size_t(i)]); return; }
        if (a >= 0x08000 && a < 0x0a000) { store(m.vram_[(a - 0x08000) >> 1]); return; }
        if (a >= 0x0a000 && a < 0x0b000) { store(m.rcram_[(a - 0x0a000) >> 1]); return; }
        if (a >= 0x0b000 && a < 0x0b002) { m.sound_.set_halt(!(v & 1)); return; }
        if (a >= 0x0c000 && a < 0x0c002) { m.video_.scolst_w(v); return; }
        if (a >= 0x0d000 && a < 0x0d004) { m.video_.slincs_w(int((a - 0x0d000) >> 1), v); return; }
        if (a >= 0x0e000 && a < 0x0e002) { m.video_.slock_w(v); return; }
        if (a >= 0x0f000 && a < 0x0f002) { m.math_cpu_->set_test(true); return; }
        if (a >= 0x10000 && a < 0x20000) { if (mask & 0xff) m.sound_.space_w(uint16_t((a - 0x10000) >> 1), uint8_t(v)); return; }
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
// Math CPU
// ---------------------------------------------------------------------------
struct TX1::MathBus : Bus86 {
    TX1& m;
    explicit MathBus(TX1& g) : m(g) {}

    uint16_t rom(uint32_t a) const { return uint16_t(m.math_rom_[a] | (m.math_rom_[a + 1] << 8)); }
    uint16_t rd16(uint32_t a)
    {
        if (a < 0x00800) return m.math_ram_[a >> 1];
        if (a < 0x01000) return m.math_.spcs_ram_r(a - 0x00800);
        if (a < 0x02000) return m.rcram_[(a - 0x01000) >> 1];
        if (a >= 0x02000 && a < 0x02300) return m.objram_[(a - 0x02000) >> 1];
        if (a >= 0x03000 && a < 0x04000) return m.math_.math_r(a - 0x03000);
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
        if (a >= 0x02400 && a < 0x02800) { m.video_.bankcs_w(a - 0x02400, v); return; }
        if (a >= 0x02800 && a < 0x02c00) { m.math_cpu_->set_test(false); m.math_cpu_->end_timeslice(); return; } // halt
        if (a >= 0x02c00 && a < 0x03000) { m.video_.flgcs_w(v); return; }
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

TX1::TX1()
{
    info_.id = "tx1";
    info_.title = "TX-1 (3 screens)";
    info_.year = "1983";
    info_.maker = "Tatsumi";
    info_.native_width = tatsumi::TX1Video::W;
    info_.native_height = tatsumi::TX1Video::H;
    info_.refresh = FPS;
    info_.aspect = 3.0 * 4.0 / 3.0;
}

TX1::~TX1() = default;

bool TX1::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    // Pool every TX-1 zip found next to it (old and new MAME names), then use
    // the most complete board. Chips are matched by CRC, so names do not matter.
    const auto dir = std::filesystem::path(rom_path).parent_path();
    for (const char* z : {"tx1.zip", "tx1jc.zip", "tx1jb.zip", "tx1a.zip"}) {
        const auto p = dir / z;
        std::string perr;
        if (std::filesystem::exists(p) && !std::filesystem::equivalent(p, rom_path)) roms_.add(p.string(), perr);
    }
    static const char* names[TX1_VARIANTS] = {"Tatsumi, Japan rev. C", "Tatsumi, Japan rev. B", "Atari/Namco/Taito licence",
                                              "Tatsumi rev. C, two object ROMs missing"};
    std::string first_err;
    variant_ = -1;
    for (int v = 0; v < TX1_VARIANTS && variant_ < 0; ++v) {
        std::string e;
        if (roms_.build(tx1_regions(v), e)) variant_ = v;
        else if (first_err.empty()) first_err = e;
    }
    if (variant_ < 0) { err = first_err; return false; }
    atari_ = variant_ == TX1_ATARI;
    VP_INFO("tx1: using the %s board", names[variant_]);
    if (variant_ == TX1_JC_INCOMPLETE)
        VP_WARN("tx1: tx1_18b.ic258 and tx1_19b.ic281 are missing (not in MAME 0.139 sets); objects will look wrong. "
                "Add tx1jc.zip or tx1jb.zip from a current MAME set, or the Atari set (tx1.zip in current MAME, tx1a.zip in old ones).");
    info_.title = std::string("TX-1 (") + (atari_ ? "Atari/Namco/Taito" : "Tatsumi") + ", 3 screens)";
    main_rom_ = roms_.region("main_cpu");
    math_rom_ = roms_.region("math_cpu");
    tatsumi::TX1Video::Regions r;
    r.gfx3 = &roms_.region("gfx3");
    r.proms = &roms_.region("proms");
    r.user3 = &roms_.region("user3");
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
    // MAME default DIP switches: 1 coin 1 credit, difficulty D, game time B
    // (Atari set: no bonus adder)
    dsw_ = atari_ ? 0xeb00 : 0x0b00;
    reset();
    return true;
}

void TX1::reset()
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

void TX1::apply_inputs(const Inputs& in)
{
    // wheel and pedals: incremental 4-bit counters, as on Buggy Boy
    auto follow = [](float& pos, float target, float max_step) { pos += std::clamp(target - pos, -max_step, max_step); };
    // the game clamps its integrated wheel angle at +-56: full deflection = full lock
    follow(wheel_, in.steer * 56.0f, 6.0f);
    follow(accel_, in.accel * 22.0f, 5.0f);
    follow(brake_, in.brake * 22.0f, 5.0f);
    auto nib = [](float p) { return uint8_t(int(std::lround(p)) & 0xf); };
    auto& si = sound_.in;
    si.steer = nib(wheel_);
    si.accel = nib(accel_);
    si.brake = nib(brake_);
    uint8_t c = 0;
    if (in.coin1) c |= 0x01;
    if (in.coin2) c |= 0x02;
    if (in.test) c |= 0x04;
    if (!in.gear_high) c |= 0x08;   // set = low gear
    if (in.service) c |= 0x10;
    si.ppi_c = c;
    si.ppi_d = 0x80;
}

void TX1::run_frame(const Inputs& in)
{
    apply_inputs(in);
    const int per_line = int(std::lround(double(CPU_CLOCK) / FPS / VTOTAL)); // ~320
    const int z_per_line = int(std::lround(double(tatsumi::TX1Sound::Z80_CLOCK) / FPS / VTOTAL)); // ~240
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
            std::copy(video_.road(), video_.road() + rod_.size(), rod_.begin());
            video_.draw_chars(snap_vram_.data(), chr_.data());
        }
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> TX1::save_state() const
{
    StateWriter w;
    w.tag("VPOINT-TX1-2");
    w.put(variant_);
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
    return w.data;
}

bool TX1::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("VPOINT-TX1-2");
    int var = -1;
    r.get(var);
    if (var != variant_) return false;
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
    if (!r.ok || !main_cpu_->load(a) || !math_cpu_->load(b) || !sound_.load(snd)) return false;
    return true;
}

// ---------------------------------------------------------------------------
// Debugging
// ---------------------------------------------------------------------------
void TX1::dump_sprites(FILE* f) const
{
    std::vector<tatsumi::BBObjInfo> objs;
    video_.list_objects(snap_obj_.data(), objs);
    for (auto& o : objs)
        std::fprintf(f, "  obj %2d code %02x x %4d y %3d bottom %3d xs %02x ys %04x dy %04x inv %.3f road@bottom %.3f\n", o.index,
                     o.code, o.x, o.y, o.bottom, o.x_scale, o.y_scale, o.y_step, object_inv(o),
                     o.bottom >= 0 ? line_inv_[std::min(o.bottom, H - 1)] : -1.0f);
}

void TX1::dump_road(FILE* f) const
{
    std::fprintf(f, "horizon %d active %d\n", horizon_, road_active_ ? 1 : 0);
    for (int y = 0; y < H; y += 4) {
        int n = 0, l = -1, rr = -1;
        const uint8_t* row = rod_.data() + size_t(y) * tatsumi::TX1Video::W;
        for (int x = 0; x < tatsumi::TX1Video::W; ++x)
            if (row[x] & 0x40) { ++n; if (l < 0) l = x; rr = x; }
        std::fprintf(f, "  line %3d road px %3d [%3d..%3d] inv %.3f\n", y, n, l, rr, line_inv_[y]);
    }
}

// ---------------------------------------------------------------------------
// Depth and rendering
// ---------------------------------------------------------------------------
// Depth model (as Buggy Boy, measured for TX-1): objects on the road obey
// base_line = H0 + SPAN * zoom/128 with SPAN = 54.6 lines and H0 = 125.3 on
// level road; the player's car (drawn 1:1) touches the road on line 234.
static constexpr float SPAN = 54.6f, H0_LEVEL = 125.3f, CAR_LINE = 234.0f;
static constexpr float CAR_ZOOM = (CAR_LINE - H0_LEVEL) / SPAN;

static bool is_player_part(const tatsumi::BBObjInfo& o)
{
    // the player's car (drawn 1:1 at the bottom)
    return o.x_scale == 0x80 && o.bottom >= 175;
}

float TX1::object_inv(const tatsumi::BBObjInfo& o) const
{
    if (is_player_part(o)) return 1.0f;
    return (float(o.x_scale) / 128.0f) / CAR_ZOOM;
}

void TX1::analyse_depth()
{
    // the road layer tells whether a 3D scene is on screen
    horizon_ = -1;
    for (int y = 0; y < H; ++y) {
        const uint8_t* row = rod_.data() + size_t(y) * tatsumi::TX1Video::W;
        int n = 0;
        for (int x = 0; x < tatsumi::TX1Video::W; x += 4) n += (video_.combine(0, row[x], 0) >> 6) == 3 ? 1 : 0;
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

void TX1::begin_render(const stereo::Settings&)
{
    analyse_depth();
    fb_ = Feedback{};
    if (!road_active_) return;
    const int w = int(tatsumi::TX1Video::W);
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

Feedback TX1::feedback() const
{
    Feedback f = fb_;
    f.speed_kmh = float(main_ram_[0x5a0 >> 1]) / 9.0f; // as on the speedometer
    f.top_kmh = 420.0f;
    return f;
}

std::string TX1::stereo_debug() const
{
    char b[96];
    std::snprintf(b, sizeof b, "road active=%d horizon=%d vanishing=%.1f", road_active_ ? 1 : 0, horizon_, h0_);
    return b;
}

namespace {
struct ObjSplat : tatsumi::BBObjSink {
    uint8_t* buf; int W, Hh, s;
    const stereo::Eye* eye;
    const TX1* g;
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

void TX1::render(const RenderOptions& opt, Image& out)
{
    using V = tatsumi::TX1Video;
    const int s = std::clamp(opt.scale, 1, 8);
    const stereo::Eye e = road_active_ ? opt.eye : stereo::Eye{};
    const int OW = V::W * s, OH = V::H * s;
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
    out.resize(OW, OH);
    std::vector<uint8_t> cbuf(static_cast<size_t>(OW)), rbuf(static_cast<size_t>(OW));
    int csh_prev = 1 << 30, rsh_prev = 1 << 30;
    for (int Y = 0; Y < OH; ++Y) {
        const int y = Y / s;
        const bool backdrop = y >= 64 && y < 128; // the band the scroll register moves
        const int csh = e.shift_px(backdrop ? stereo::INV_NEAR_BG : e.inv_hud, s);
        const int rsh = e.shift_px(line_inv_[y], s);
        const uint8_t* crow = chr_.data() + size_t(y) * V::W;
        const uint8_t* rrow = rod_.data() + size_t(y) * V::W;
        const uint8_t* orow = ob.data() + size_t(Y) * OW;
        uint32_t* dst = out.row(Y);
        // expand the shifted native rows to output resolution, repeating the
        // outermost columns so shifted layers leave no gaps
        auto expand = [&](const uint8_t* src, int sh, std::vector<uint8_t>& dstv) {
            for (int X = 0; X < OW; ++X) dstv[size_t(X)] = src[std::clamp(floor_div(X - sh, s), 0, V::W - 1)];
        };
        if (Y % s == 0 || csh_prev != csh) expand(crow, csh, cbuf);
        if (Y % s == 0 || rsh_prev != rsh) expand(rrow, rsh, rbuf);
        csh_prev = csh; rsh_prev = rsh;
        video_.combine_row(cbuf.data(), rbuf.data(), orow, OW, dst);
    }
}

} // namespace vp
