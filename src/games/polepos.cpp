#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include <cstdio>
#include "games/polepos.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "core/log.h"
#include "core/state.h"
#include "mb88.h"
#include "video/canvas.h"
#include "video/road_feel.h"
#include "z8002.h"

namespace vp {

using L = LoadType;
#include "games/gen/polepos_roms.inc"

static std::vector<RegionSpec> strip_unused(std::vector<RegionSpec> r)
{
    r.erase(std::remove_if(r.begin(), r.end(), [](const RegionSpec& s) {
                return std::string(s.name) == "user1" || std::string(s.name) == "cpu_pals";
            }), r.end());
    return r;
}

// Namco custom MCU firmware (MAME device ROMs)
static std::vector<RegionSpec> mcu_regions()
{
    return {{"fw51", 0x400, {{"51xx.bin", 0xc2f57ef8, 0x400, 0}}},
            {"fw52", 0x400, {{"52xx.bin", 0x3257d11e, 0x400, 0}}},
            {"fw53", 0x400, {{"53xx.bin", 0xb326fecb, 0x400, 0}}},
            {"fw54", 0x400, {{"54xx.bin", 0xee7357e0, 0x400, 0}}}};
}

static constexpr int SCREEN_W = 256, SCREEN_H = 224, Y0 = 16;    // visible raw lines 16..239
static constexpr int LINES = 264, CYC_LINE = 192;                  // Z80 cycles per line (3.072 MHz)
static constexpr int SLICE = 32;

// ---------------------------------------------------------------------------
// Z8002 buses
// ---------------------------------------------------------------------------
struct PolePos::Z8kMem : CompatBus {
    PolePos& m;
    int cpu;
    Z8kMem(PolePos& g, int c) : m(g), cpu(c) {}
    uint16_t read_word(uint32_t a) override { return m.z8k_read(cpu, a & 0xfffe); }
    uint8_t read_byte(uint32_t a) override
    {
        const uint16_t w = m.z8k_read(cpu, a & 0xfffe);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    void write_word(uint32_t a, uint16_t v, uint16_t mask) override { m.z8k_write(cpu, a & 0xfffe, v, mask); }
    void write_byte(uint32_t a, uint8_t v) override
    {
        m.z8k_write(cpu, a & 0xfffe, uint16_t(v | (v << 8)), (a & 1) ? 0x00ff : 0xff00);
    }
};

struct PolePos::Z8kIo : CompatBus {
    uint8_t read_byte(uint32_t) override { return 0xff; }
    void write_byte(uint32_t, uint8_t) override {}
};

static uint8_t z_rd(void* u, uint16_t a) { return static_cast<PolePos*>(u)->z80_read(a); }
static void z_wr(void* u, uint16_t a, uint8_t v) { static_cast<PolePos*>(u)->z80_write(a, v); }
static uint8_t z_in(z80* z, uint8_t p) { return static_cast<PolePos*>(z->userdata)->z80_in(p); }
static void z_out(z80* z, uint8_t p, uint8_t v) { static_cast<PolePos*>(z->userdata)->z80_out(p, v); }

// ---------------------------------------------------------------------------

PolePos::PolePos(bool pp2) : pp2_(pp2)
{
    info_.id = pp2 ? "polepos2a" : "polepos";
    info_.title = pp2 ? "Pole Position II (Atari)" : "Pole Position (Japan)";
    info_.year = pp2 ? "1983" : "1982";
    info_.maker = "Namco";
    info_.native_width = SCREEN_W;
    info_.native_height = SCREEN_H;
    info_.refresh = 3072000.0 / (LINES * CYC_LINE);
}

PolePos::~PolePos() = default;

bool PolePos::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    // the custom MCU firmware may sit in a sibling set (MAME keeps it in the
    // device zips or in polepos.zip)
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::path(rom_path).parent_path();
        for (const char* z : {"polepos.zip", "poleposj.zip", "polepos2.zip", "namco51.zip", "namco52.zip", "namco53.zip", "namco54.zip"}) {
            std::string e;
            const fs::path p = dir / z;
            if (fs::exists(p) && p != fs::path(rom_path)) roms_.add(p.string(), e);
        }
    }
    std::vector<RegionSpec> spec = strip_unused(pp2_ ? polepos2a_regions() : poleposj_regions());
    for (auto& r : mcu_regions()) spec.push_back(r);
    if (!roms_.build(spec, err)) {
        if (err.find("xx.bin") != std::string::npos)
            err += "\n(the Namco 51XX-54XX chip dumps come with MAME's polepos.zip: put it next to this set)";
        return false;
    }
    z80rom_ = roms_.region("maincpu");
    sub1_ = roms_.region("sub1");
    sub2_ = roms_.region("sub2");
    road_rom_ = roms_.region("road");
    scalelut_ = roms_.region("scalelut");
    proms_ = roms_.region("proms");
    wave_ = roms_.region("namco");
    engine_ = roms_.region("engine");
    rom52_ = roms_.region("52xx");
    fw51_ = roms_.region("fw51");
    fw52_ = roms_.region("fw52");
    fw53_ = roms_.region("fw53");
    fw54_ = roms_.region("fw54");

    // graphics (MAME gfx layouts)
    const auto& ch = roms_.region("chars");
    const auto& ti = roms_.region("tiles");
    GfxLayout c2{8, 8, 2, {0, 4}, {0, 1, 2, 3, 64, 65, 66, 67}, {0, 8, 16, 24, 32, 40, 48, 56}, 128};
    chars_ = decode_gfx(c2, ch.data(), ch.size());
    tiles_ = decode_gfx(c2, ti.data(), ti.size());
    const auto& ss = roms_.region("sprites");
    const auto& bs = roms_.region("bigsprites");
    GfxLayout small{16, 16, 4, {0, 4, uint32_t(ss.size() / 2 * 8), uint32_t(ss.size() / 2 * 8 + 4)}, {}, {}, 16 * 32};
    for (int i : {0, 1, 2, 3, 8, 9, 10, 11, 16, 17, 18, 19, 24, 25, 26, 27}) small.x_offsets.push_back(uint32_t(i));
    for (int y = 0; y < 16; ++y) small.y_offsets.push_back(uint32_t(y * 32));
    GfxLayout big{32, 32, 4, {0, 4, uint32_t(bs.size() / 2 * 8), uint32_t(bs.size() / 2 * 8 + 4)}, {}, {}, 32 * 64};
    for (int g = 0; g < 8; ++g) for (int k = 0; k < 4; ++k) big.x_offsets.push_back(uint32_t(g * 8 + k));
    for (int y = 0; y < 32; ++y) big.y_offsets.push_back(uint32_t(y * 64));
    // decode_gfx counts elements from the whole region; only the first half
    // holds element starts (planes 2/3 sit in the second half)
    {
        std::vector<uint8_t> s2(ss);
        spr_small_ = decode_gfx(small, s2.data(), s2.size());
        spr_small_.count = int(ss.size() / 2 / 64);
        std::vector<uint8_t> b2(bs);
        spr_big_ = decode_gfx(big, b2.data(), b2.size());
        spr_big_.count = int(bs.size() / 2 / 256);
    }
    build_palette();

    mem1_ = std::make_unique<Z8kMem>(*this, 0);
    mem2_ = std::make_unique<Z8kMem>(*this, 1);
    io_ = std::make_unique<Z8kIo>();
    sub_[0] = std::make_unique<z8002_device>(*mem1_, *io_);
    sub_[1] = std::make_unique<z8002_device>(*mem2_, *io_);
    // custom MCUs: MB8843 (10-bit program, 6-bit data) / MB8844
    mcu51_ = std::make_unique<mb88_cpu_device>(10, 6);
    mcu52_ = std::make_unique<mb88_cpu_device>(10, 6);
    mcu53_ = std::make_unique<mb88_cpu_device>(10, 6);
    mcu54_ = std::make_unique<mb88_cpu_device>(10, 6);
    mcu51_->set_rom(fw51_.data(), fw51_.size());
    mcu52_->set_rom(fw52_.data(), fw52_.size());
    mcu53_->set_rom(fw53_.data(), fw53_.size());
    mcu54_->set_rom(fw54_.data(), fw54_.size());

    // 51XX: inputs and coins
    mcu51_->m_read_k = [this] { return u8((rw51_ << 3) | (port51_ & 7)); };
    mcu51_->m_read_r[0] = [this] { return u8(dswb_ & 15); };
    mcu51_->m_read_r[1] = [this] { return u8(dswb_ >> 4); };
    mcu51_->m_read_r[2] = [this] { return u8(in0_ & 15); };
    mcu51_->m_read_r[3] = [this] { return u8(in0_ >> 4); };
    mcu51_->m_write_o_cb = [this](offs_t, u8 v, u8) { port51_ = v; };
    // 53XX: steering and DIP switch A
    mcu53_->m_read_k = [] { return u8(0); };
    mcu53_->m_read_r[0] = [this] { return steering_changed(); };
    mcu53_->m_read_r[1] = [this] { return steer_delta_; };
    mcu53_->m_read_r[2] = [this] { return u8(dswa_ & 15); };
    mcu53_->m_read_r[3] = [this] { return u8(dswa_ >> 4); };
    mcu53_->m_write_o_cb = [this](offs_t, u8 v, u8) { port53_ = v; };
    // 52XX: speech samples
    mcu52_->m_read_k = [this] { return u8(cmd52_ & 15); };
    mcu52_->m_read_si = [] { return 1; };
    mcu52_->m_read_r[0] = [this] { return u8((addr52_ < rom52_.size() ? rom52_[addr52_] : 0xff) & 15); };
    mcu52_->m_read_r[1] = [this] { return u8((addr52_ < rom52_.size() ? rom52_[addr52_] : 0xff) >> 4); };
    mcu52_->m_write_r[2] = [this](u8 v) { addr52_ = uint16_t((addr52_ & 0xfff0) | (v & 15)); };
    mcu52_->m_write_r[3] = [this](u8 v) { addr52_ = uint16_t((addr52_ & 0xff0f) | ((v & 15) << 4)); };
    mcu52_->m_write_o_cb = [this](offs_t, u8 v, u8) { addr52_ = uint16_t((addr52_ & 0x00ff) | (v << 8)); };
    mcu52_->m_write_p = [this](u8 v) { sound_.dac52(v & 15); };
    // 54XX: noise
    mcu54_->m_read_k = [this] { return u8(cmd54_ >> 4); };
    mcu54_->m_read_r[0] = [this] { return u8(cmd54_ & 15); };
    mcu54_->m_write_o_cb = [this](offs_t, u8 v, u8 mask) {
        if (mask == 0x0f) sound_.dac54(0, v & 15);
        else sound_.dac54(1, v >> 4);
    };
    mcu54_->m_write_r[1] = [this](u8 v) { sound_.dac54(2, v & 15); };

    sound_.attach(&wave_, &engine_);
    reset();
    return true;
}

void PolePos::build_palette()
{
    const uint8_t* p = proms_.data();
    auto comp = [](uint8_t v) { return 0x0e * (v & 1) + 0x1f * ((v >> 1) & 1) + 0x43 * ((v >> 2) & 1) + 0x8f * ((v >> 3) & 1); };
    for (int i = 0; i < 128; ++i)
        colors_[size_t(i)] = 0xff000000u | (uint32_t(comp(p[0x200 + i])) << 16) | (uint32_t(comp(p[0x100 + i])) << 8) | uint32_t(comp(p[i]));
    for (int i = 0; i < 256; ++i) {
        const int c = p[0x300 + i] & 15;
        pen_ind_[size_t(i)] = uint16_t(c != 15 ? 0x20 + c : 0x2f);
        pen_ind_[size_t(0x100 + i)] = uint16_t(c != 15 ? 0x60 + c : 0x2f);
        pen_ind_[size_t(0x200 + i)] = uint16_t(p[0x400 + i] & 15);
    }
    for (int i = 0; i < 1024; ++i) {
        const int c = p[0xc00 + i] & 15;
        pen_ind_[size_t(0x300 + i)] = uint16_t(c != 15 ? 0x10 + c : 0x1f);
        pen_ind_[size_t(0x700 + i)] = uint16_t(c != 15 ? 0x50 + c : 0x1f);
        pen_ind_[size_t(0xb00 + i)] = uint16_t(0x40 + (p[0x800 + i] & 15));
    }
    for (int i = 0; i < 256; ++i) vpos_mod_[size_t(i)] = (p[0x500 + i] & 15) + ((p[0x600 + i] & 15) << 4) + ((p[0x700 + i] & 15) << 8);
}

void PolePos::reset()
{
    nvram_.fill(0xff);
    z80ram_.fill(0);
    sprite16_.fill(0);
    road16_.fill(0);
    alpha16_.fill(0);
    view16_.fill(0);
    road_vscroll_ = hscroll_ = 0;
    latch_ = 0;
    sub_irq_mask_ = false;
    sub_nvi_[0] = sub_nvi_[1] = false;
    sub_reset_[0] = sub_reset_[1] = true;
    z80_irq_ = z80_nmi_ = false;
    ctl06_ = 0;
    timer_state_ = read_stretch_ = timer_on_ = false;
    nmi_acc_ = nmi_period_ = 0;
    port51_ = rw51_ = port53_ = cmd52_ = cmd54_ = 0;
    addr52_ = 0;
    mcu_acc_ = 0;
    steer_last_ = steer_now_ = steer_delta_ = 0;
    steer_accum_ = 0;
    steer_pos_ = 0.0f;
    auto_start_mask_ = true;
    adc_result_ = 0;
    adc_intr_ = false;
    adc_countdown_ = -1;
    last_result_ = last_signed_ = last_unsigned_ = 0;
    line_ = line_cycles_ = 0;
    audio_acc_ = 0;
    audio_.clear();
    sound_.reset();

    z80_init(&z_);
    z_.read_byte = &z_rd;
    z_.write_byte = &z_wr;
    z_.port_in = &z_in;
    z_.port_out = &z_out;
    z_.userdata = this;
    z80_budget_ = 0;
    sub_budget_[0] = sub_budget_[1] = 0;
    for (auto* m : {mcu51_.get(), mcu52_.get(), mcu53_.get(), mcu54_.get()}) m->set_reset_line(true);
    // latch outputs start low: 5xXX and Z8002s held in reset
    for (int b = 0; b < 8; ++b) latch_w(b, false);
}

// ---------------------------------------------------------------------------
// Z80
// ---------------------------------------------------------------------------
uint8_t PolePos::z80_read(uint16_t a)
{
    if (a < 0x3000) return z80rom_[a];
    if (a < 0x4000) return nvram_[a & 0x7ff];
    if (a < 0x4800) return uint8_t(sprite16_[a & 0x7ff]);
    if (a < 0x4c00) return uint8_t(road16_[a & 0x3ff]);
    if (a < 0x5000) return uint8_t(alpha16_[a & 0x3ff]);
    if (a < 0x5800) return uint8_t(view16_[a & 0x7ff]);
    if (a >= 0x8000 && a < 0x9000) {
        const int o = a & 0x3ff;
        return o < 0x3c0 ? z80ram_[size_t(o)] : sound_.wsg_r(o - 0x3c0);
    }
    if (a >= 0x9000 && a < 0xa000) return (a & 0x100) ? ctl06_ : data06_r();
    if (a >= 0xa000 && a < 0xb000 && (a & 0x300) == 0) {
        uint8_t r = 0xff;
        if (line_ >= 128) r ^= 0x02;
        if (adc_intr_) r ^= 0x08; // ADC end flag (active low)
        return r;
    }
    return 0xff;
}

void PolePos::z80_write(uint16_t a, uint8_t v)
{
    if (a < 0x3000) return;
    if (a < 0x4000) { nvram_[a & 0x7ff] = v; return; }
    if (a < 0x4800) { auto& w = sprite16_[a & 0x7ff]; w = uint16_t((w & 0xff00) | v); return; }
    if (a < 0x4c00) { auto& w = road16_[a & 0x3ff]; w = uint16_t((w & 0xff00) | v); return; }
    if (a < 0x5000) { auto& w = alpha16_[a & 0x3ff]; w = uint16_t((w & 0xff00) | v); return; }
    if (a < 0x5800) { auto& w = view16_[a & 0x7ff]; w = uint16_t((w & 0xff00) | v); return; }
    if (a >= 0x8000 && a < 0x9000) {
        const int o = a & 0x3ff;
        if (o < 0x3c0) z80ram_[size_t(o)] = v;
        else sound_.wsg_w(o - 0x3c0, v);
        return;
    }
    if (a >= 0x9000 && a < 0xa000) { if (a & 0x100) ctrl06_w(v); else data06_w(v); return; }
    if (a >= 0xa000 && a < 0xb000) {
        switch ((a >> 8) & 3) {
            case 0: latch_w(a & 7, v & 1); break;
            case 1: break; // watchdog
            case 2: sound_.engine_lsb(v); break;
            case 3: sound_.engine_msb(v); break;
        }
    }
}

uint8_t PolePos::z80_in(uint8_t port)
{
    if (port == 0) { adc_intr_ = false; return adc_result_; }
    return 0xff;
}

void PolePos::z80_out(uint8_t port, uint8_t)
{
    if (port == 0) { adc_intr_ = false; adc_countdown_ = 584; } // 73 clocks at 384 kHz
}

void PolePos::latch_w(int bit, bool v)
{
    const bool old = (latch_ >> bit) & 1;
    latch_ = uint8_t((latch_ & ~(1 << bit)) | (v ? 1 << bit : 0));
    switch (bit) {
        case 0: if (!v) z80_irq_ = false; break;                                         // IRQON
        case 1: for (auto* m : {mcu51_.get(), mcu52_.get(), mcu53_.get(), mcu54_.get()}) m->set_reset_line(!v); break; // IOSEL
        case 2: sound_.sound_enable(v); break;                                           // CLSON
        case 3: break;                                                                   // GASEL
        case 4: case 5: {                                                                // RESB / RESA
            const int c = bit - 4;
            if (!v) sub_reset_[c] = true;
            else if (sub_reset_[c] || !old) { sub_reset_[c] = false; sub_[c]->reset(); }
            break;
        }
        case 6: auto_start_mask_ = !v; break;                                            // SB0
        case 7: break;                                                                   // CHACL
    }
}

// ---------------------------------------------------------------------------
// 06XX and the custom chips (MAME namco06 / 51 / 52 / 53 / 54)
// ---------------------------------------------------------------------------
void PolePos::set_nmi(bool state)
{
    if (state && !z80_nmi_) z80_gen_nmi(&z_);
    z80_nmi_ = state;
}

void PolePos::set_chipsel(int i, bool state)
{
    mb88_cpu_device* m[4] = {mcu51_.get(), mcu53_.get(), mcu52_.get(), mcu54_.get()};
    if (!m[i]->in_reset()) m[i]->set_input_line(MB88XX_IRQ_LINE, state);
    else m[i]->m_if = state ? 1 : 0;
}

void PolePos::nmi06_tick()
{
    timer_state_ = !timer_state_;
    if (timer_state_) rw51_ = (ctl06_ >> 4) & 1;
    set_nmi(timer_state_ && !read_stretch_);
    read_stretch_ = false;
    for (int i = 0; i < 4; ++i) set_chipsel(i, ((ctl06_ >> i) & 1) && timer_state_);
}

void PolePos::ctrl06_w(uint8_t v)
{
    ctl06_ = v;
    if ((v & 0xe0) == 0) {
        timer_on_ = false;
        timer_state_ = false;
        set_nmi(false);
        for (int i = 0; i < 4; ++i) set_chipsel(i, false);
    } else {
        if (v & 0x10) { set_nmi(false); read_stretch_ = true; }
        else read_stretch_ = false;
        const int divisor = 1 << ((v & 0xe0) >> 5);
        nmi_period_ = divisor * 32;          // half period of clock / divisor (48 kHz), in Z80 cycles
        nmi_acc_ = nmi_period_ - 64 + (line_cycles_ & 63); // first edge at the next 48 kHz tick
        timer_on_ = true;
    }
}

uint8_t PolePos::data06_r()
{
    uint8_t r = 0xff;
    if (!(ctl06_ & 0x10)) return 0;
    if (ctl06_ & 1) r &= port51_;
    if (ctl06_ & 2) r &= port53_;
    return r;
}

void PolePos::data06_w(uint8_t v)
{
    if (ctl06_ & 0x10) return;
    if (ctl06_ & 1) port51_ = v;
    if (ctl06_ & 4) cmd52_ = v;
    if (ctl06_ & 8) cmd54_ = v;
}

uint8_t PolePos::steering_changed()
{
    steer_accum_ += int8_t(uint8_t(steer_now_ - steer_last_)) * 2;
    steer_last_ = steer_now_;
    if (steer_accum_ < 0) { steer_delta_ = 0; ++steer_accum_; }
    else if (steer_accum_ > 0) { steer_delta_ = 1; --steer_accum_; }
    return uint8_t(steer_accum_ & 1);
}

// ---------------------------------------------------------------------------
// Z8002s
// ---------------------------------------------------------------------------
uint16_t PolePos::z8k_read(int cpu, uint32_t a)
{
    if (a < 0x8000) {
        if (pp2_ && cpu == 0 && a >= 0x4000 && a < 0x6000) {
            // Pole Position II: multiplier chip at IC25
            const int off = int((a - 0x4000) >> 1) & 0x1ff;
            int result;
            if (off < 0x100) { last_signed_ = off & 0xff; result = last_result_ & 0xff; }
            else {
                last_unsigned_ = off & 0xff;
                result = (last_result_ >> 8) & 0xff;
                last_result_ = int8_t(last_signed_) * uint8_t(last_unsigned_);
            }
            return uint16_t(result | (result << 8));
        }
        const auto& r = cpu ? sub2_ : sub1_;
        return uint16_t((r[a] << 8) | r[a + 1]);
    }
    if (a < 0x9000) return sprite16_[(a >> 1) & 0x7ff];
    if (a < 0x9800) return road16_[(a >> 1) & 0x3ff];
    if (a < 0xa000) return alpha16_[(a >> 1) & 0x3ff];
    if (a < 0xb000) return view16_[(a >> 1) & 0x7ff];
    return 0xffff;
}

static void combine(uint16_t& d, uint16_t v, uint16_t mask) { d = uint16_t((d & ~mask) | (v & mask)); }

void PolePos::z8k_write(int cpu, uint32_t a, uint16_t v, uint16_t mask)
{
    if (a < 0x8000) {
        if (a >= 0x6000) { // NVI enable / acknowledge
            const uint16_t d = v & 1;
            sub_irq_mask_ = d;
            if (!d) sub_nvi_[cpu] = false, sub_[cpu]->set_input_line(z8002_device::NVI_LINE, CLEAR_LINE);
        }
        return;
    }
    if (a < 0x9000) { combine(sprite16_[(a >> 1) & 0x7ff], v, mask); return; }
    if (a < 0x9800) { combine(road16_[(a >> 1) & 0x3ff], v, mask); return; }
    if (a < 0xa000) { combine(alpha16_[(a >> 1) & 0x3ff], v, mask); return; }
    if (a < 0xb000) { combine(view16_[(a >> 1) & 0x7ff], v, mask); return; }
    if (a >= 0xc000) {
        if ((a & 0x0100) == 0) combine(hscroll_, v, mask);
        else combine(road_vscroll_, v, mask);
    }
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------
void PolePos::apply_inputs(const Inputs& in)
{
    uint8_t in0 = 0xff;
    if (in.gear_high) in0 &= ~0x02;
    if (!auto_start_mask_) in0 &= ~0x04;
    if (in.coin1) in0 &= ~0x10;
    if (in.coin2) in0 &= ~0x20;
    if (in.service) in0 &= ~0x40;
    if (in.test) in0 &= ~0x80;
    in0_ = in0;
    if (pp2_) { dswa_ = 0xfb; dswb_ = 0xff; } // polepos2: mph (US), demo sounds on
    else { dswa_ = 0xff; dswb_ = 0x6b; }      // polepos: defaults
    accel_ = uint8_t(std::lround(std::clamp(in.accel, 0.0f, 1.0f) * 0x90));
    brake_ = uint8_t(std::lround(std::clamp(in.brake, 0.0f, 1.0f) * 0x90));
    // the wheel is an optical encoder and the game steers by its steps
    // (each step turns the car), so the wheel / stick position sets how many
    // steps go by per frame, as MAME does for keyboard and analogue input
    steer_pos_ += std::clamp(in.steer, -1.0f, 1.0f) * 3.0f;
    steer_now_ = uint8_t(int(std::lround(steer_pos_)) & 0xff);
    if (steer_pos_ > 1e6f || steer_pos_ < -1e6f) steer_pos_ = std::fmod(steer_pos_, 256.0f);
}

void PolePos::run_slice(int cycles)
{
    // Z80
    if (z80_irq_) z_.int_pending = true, z_.int_data = 0xff;
    z80_budget_ += cycles;
    while (z80_budget_ > 0) {
        const unsigned long before = z_.cyc;
        z80_step(&z_);
        z80_budget_ -= int(z_.cyc - before);
    }
    // Z8002s
    for (int c = 0; c < 2; ++c) {
        if (sub_reset_[c]) continue;
        sub_budget_[c] += cycles;
        if (sub_budget_[c] > 0) sub_budget_[c] -= sub_[c]->run(sub_budget_[c]);
    }
    // custom MCUs: clock / 6 = 1/12 of the Z80 clock
    mcu_acc_ += cycles;
    const int mc = mcu_acc_ / 12;
    if (mc > 0) {
        mcu_acc_ -= mc * 12;
        for (auto* m : {mcu51_.get(), mcu53_.get(), mcu52_.get(), mcu54_.get()}) m->run(mc);
    }
    // 06XX clock
    if (timer_on_ && nmi_period_ > 0) {
        nmi_acc_ += cycles;
        while (nmi_acc_ >= nmi_period_) { nmi_acc_ -= nmi_period_; nmi06_tick(); }
    }
    // ADC
    if (adc_countdown_ >= 0 && (adc_countdown_ -= cycles) < 0) {
        adc_result_ = (latch_ & 8) ? brake_ : accel_;
        adc_intr_ = true;
    }
    // sound: one 48 kHz sample per 64 Z80 cycles
    audio_acc_ += cycles;
    while (audio_acc_ >= 64) {
        audio_acc_ -= 64;
        int16_t l, r;
        sound_.sample(l, r);
        audio_.push_back(l);
        audio_.push_back(r);
    }
}

void PolePos::run_frame(const Inputs& in)
{
    apply_inputs(in);
    for (line_ = 0; line_ < LINES; ++line_) {
        if ((line_ == 64 || line_ == 192) && (latch_ & 1)) z80_irq_ = true;
        if (line_ == 240) {
            if (sub_irq_mask_)
                for (int c = 0; c < 2; ++c) { sub_nvi_[c] = true; sub_[c]->set_input_line(z8002_device::NVI_LINE, ASSERT_LINE); }
            mcu51_->set_input_line(MB88XX_TC_LINE, CLEAR_LINE); // VBLANK on
        }
        if (line_ == 16) mcu51_->set_input_line(MB88XX_TC_LINE, ASSERT_LINE);
        for (line_cycles_ = 0; line_cycles_ < CYC_LINE; line_cycles_ += SLICE) run_slice(SLICE);
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> PolePos::save_state() const
{
    StateWriter w;
    w.tag(pp2_ ? "PS86-POLEPOS2-1" : "PS86-POLEPOS-1");
    w.put(z_);
    w.blob(sub_[0]->save());
    w.blob(sub_[1]->save());
    for (auto* m : {mcu51_.get(), mcu52_.get(), mcu53_.get(), mcu54_.get()}) w.blob(m->save());
    w.bytes(nvram_.data(), nvram_.size());
    w.bytes(z80ram_.data(), z80ram_.size());
    w.bytes(sprite16_.data(), sprite16_.size() * 2);
    w.bytes(road16_.data(), road16_.size() * 2);
    w.bytes(alpha16_.data(), alpha16_.size() * 2);
    w.bytes(view16_.data(), view16_.size() * 2);
    w.put(road_vscroll_); w.put(hscroll_); w.put(latch_); w.put(sub_irq_mask_); w.put(sub_nvi_); w.put(sub_reset_);
    w.put(z80_irq_); w.put(z80_nmi_); w.put(ctl06_); w.put(timer_state_); w.put(read_stretch_); w.put(nmi_acc_); w.put(nmi_period_);
    w.put(timer_on_); w.put(port51_); w.put(rw51_); w.put(port53_); w.put(cmd52_); w.put(cmd54_); w.put(addr52_); w.put(mcu_acc_);
    w.put(steer_last_); w.put(steer_delta_); w.put(steer_accum_); w.put(auto_start_mask_); w.put(steer_pos_);
    w.put(adc_result_); w.put(adc_intr_); w.put(adc_countdown_);
    w.put(last_result_); w.put(last_signed_); w.put(last_unsigned_);
    w.put(z80_budget_); w.put(sub_budget_); w.put(audio_acc_);
    sound_.save(w);
    return w.data;
}

bool PolePos::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect(pp2_ ? "PS86-POLEPOS2-1" : "PS86-POLEPOS-1");
    if (!r.ok) return false;
    z80 z;
    r.get(z);
    std::vector<uint8_t> s0, s1, m[4];
    r.blob(s0);
    r.blob(s1);
    for (auto& v : m) r.blob(v);
    if (!r.ok || !sub_[0]->load(s0) || !sub_[1]->load(s1)) return false;
    mb88_cpu_device* mc[4] = {mcu51_.get(), mcu52_.get(), mcu53_.get(), mcu54_.get()};
    for (int i = 0; i < 4; ++i) if (!mc[i]->load(m[i])) return false;
    r.bytes(nvram_.data(), nvram_.size());
    r.bytes(z80ram_.data(), z80ram_.size());
    r.bytes(sprite16_.data(), sprite16_.size() * 2);
    r.bytes(road16_.data(), road16_.size() * 2);
    r.bytes(alpha16_.data(), alpha16_.size() * 2);
    r.bytes(view16_.data(), view16_.size() * 2);
    r.get(road_vscroll_); r.get(hscroll_); r.get(latch_); r.get(sub_irq_mask_); r.get(sub_nvi_); r.get(sub_reset_);
    r.get(z80_irq_); r.get(z80_nmi_); r.get(ctl06_); r.get(timer_state_); r.get(read_stretch_); r.get(nmi_acc_); r.get(nmi_period_);
    r.get(timer_on_); r.get(port51_); r.get(rw51_); r.get(port53_); r.get(cmd52_); r.get(cmd54_); r.get(addr52_); r.get(mcu_acc_);
    r.get(steer_last_); r.get(steer_delta_); r.get(steer_accum_); r.get(auto_start_mask_); r.get(steer_pos_);
    r.get(adc_result_); r.get(adc_intr_); r.get(adc_countdown_);
    r.get(last_result_); r.get(last_signed_); r.get(last_unsigned_);
    r.get(z80_budget_); r.get(sub_budget_); r.get(audio_acc_);
    sound_.load(r);
    if (!r.ok) return false;
    z.read_byte = &z_rd;
    z.write_byte = &z_wr;
    z.port_in = &z_in;
    z.port_out = &z_out;
    z.userdata = this;
    z_ = z;
    return true;
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
float PolePos::road_line_inv(int y) const
{
    // the road is 3.5 * (y - 124.5) pixels wide (straight road, measured);
    // the player's car stands on raw line 227
    return std::max(0.0f, float(y) - 124.5f) / 102.5f;
}

// one road line as MAME draws it (pens 0xb00 + ...), 8 pixels of slop
void PolePos::road_line(int y, uint16_t* line, int& xscroll) const
{
    const uint8_t* bits1 = road_rom_.data() + 0x2000;
    const uint8_t* bits2 = road_rom_.data() + 0x4000;
    const int yoffs = ((vpos_mod_[size_t(y)] + road_vscroll_) >> 3) & 0x1ff;
    const int roadpal = road16_[size_t(yoffs)] & 15;
    const int pen_base = 0xb00 + (roadpal << 6);
    int xoffs = road16_[0x380 + size_t(y & 0x7f)] & 0x3ff;
    xscroll = xoffs & 7;
    xoffs &= ~7;
    uint16_t* dst = line;
    for (int x = 0; x < 256 / 8 + 1; ++x, xoffs += 8) {
        if (xoffs & 0x200) { for (int i = 0; i < 8; ++i) *dst++ = uint16_t(pen_base); continue; }
        const int ro = ((y & 0x7f) << 6) + ((xoffs & 0x1f8) >> 3);
        const int control = road_rom_[size_t(ro)];
        const int b1 = bits1[ro];
        const int b2 = bits2[(ro & 0xfff) | ((ro & 0x1000) >> 1)];
        int roadval = control & 0x3f;
        const int carin = control >> 7;
        for (int i = 8; i > 0; --i) {
            int bits = ((b1 >> i) & 1) + (((b2 >> i) & 1) << 1);
            if (!carin && bits) ++bits;
            *dst++ = uint16_t(pen_base | (roadval & 0x3f));
            roadval += bits;
        }
    }
}

void PolePos::begin_render(const stereo::Settings&)
{
    road_active_ = (latch_ & 0x80) != 0 || true;
    for (int y = 0; y < 256; ++y) line_inv_[y] = y >= 128 ? road_line_inv(y) : 0.0f;
    fb_ = Feedback{};
    // road feel: the road (tarmac, lines, kerbs) is what is not grass
    road_feel(SCREEN_H, SCREEN_W * 0.5f, float(SCREEN_W),
              [&](int ny, float& l, float& r) {
                  const int y = ny + Y0;
                  if (y < 130) return false;
                  uint16_t line[256 + 16];
                  int xs;
                  road_line(y, line, xs);
                  return longest_run(SCREEN_W, [&](int x) {
                      const uint32_t c = colors_[pen_ind_[line[x + xs]] & 0x7f];
                      const int R = c & 0xff, G = (c >> 8) & 0xff, B = (c >> 16) & 0xff;
                      return !(G > R + 30 && G > B + 30); // not grass
                  }, l, r);
              },
              [&](int ny) { return line_inv_[ny + Y0]; }, fb_);
}

std::string PolePos::stereo_debug() const { return "road"; }

Feedback PolePos::feedback() const
{
    Feedback f = fb_;
    const uint16_t v = sprite16_[0x378]; // speed shown on the HUD (BCD, km/h or mph)
    float sp = float(((v >> 8) & 15) * 100 + ((v >> 4) & 15) * 10 + (v & 15));
    if (pp2_) sp *= 1.609f; // the US set shows mph
    f.speed_kmh = sp;
    f.top_kmh = 300.0f;
    return f;
}

void PolePos::dump_sprites(FILE* f) const
{
    for (int i = 0; i < 64; ++i) {
        const uint16_t p0 = sprite16_[0x380 + i * 2], p1 = sprite16_[0x381 + i * 2];
        const uint16_t s0 = sprite16_[0x780 + i * 2], s1 = sprite16_[0x781 + i * 2];
        if (!(s0 | s1)) continue;
        const int sx = (p1 & 0x3ff) - 0x40 + 4, sy = 512 - (p0 & 0x1ff) + 1;
        std::fprintf(f, "  spr %2d x %4d y %4d sizex %2d sizey %2d code %3d big %d flip %d col %02x\n", i, sx, sy, (s1 >> 8) & 0x3f,
                     (s0 >> 8) & 0x3f, s0 & 0x7f, (s0 >> 15) & 1, (s0 >> 7) & 1, s1 & 0x3f);
    }
}

void PolePos::dump_road(FILE* f) const
{
    if (std::getenv("VP_PP_TXT"))
        for (int r = 0; r < 32; ++r) {
            std::fprintf(f, "txt %d:", r);
            for (int c = 0; c < 32; ++c) std::fprintf(f, " %04x", alpha16_[size_t(r * 32 + c)]);
            std::fprintf(f, "\n");
        }
    std::fprintf(f, "cmd52 %02x cmd54 %02x\n", cmd52_, cmd54_);
    std::fprintf(f, "latch %02x 06xx %02x vscroll %04x hscroll %04x\n", latch_, ctl06_, road_vscroll_, hscroll_);
    for (int y = 128; y < 256; y += 8) std::fprintf(f, "  line %3d xoff %03x pal %x\n", y, road16_[0x380 + (y & 0x7f)] & 0x3ff,
                                                    road16_[((vpos_mod_[size_t(y)] + road_vscroll_) >> 3) & 0x1ff] & 15);
}

void PolePos::render(const RenderOptions& opt, Image& out)
{
    const int s = std::clamp(opt.scale, 1, 16);
    const int W = SCREEN_W * s, H = SCREEN_H * s;
    out.resize(W, H);
    uint32_t* px = out.px.data();
    std::fill(out.px.begin(), out.px.end(), 0xff000000u);
    const stereo::Eye e = road_active_ ? opt.eye : stereo::Eye{};
    auto shift_of = [&](float inv) { return e.shift_px(inv, s); };
    auto color = [&](int pen) { return colors_[pen_ind_[size_t(pen)] & 0x7f]; };
    // put one native pixel (raw line y) shifted by 'sh' output pixels
    auto put = [&](int x, int y, int sh, uint32_t c) {
        const int Y = (y - Y0) * s;
        const int X = x * s + sh;
        for (int yy = 0; yy < s; ++yy) {
            uint32_t* row = px + size_t(Y + yy) * W;
            for (int xx = 0; xx < s; ++xx) { const int Xo = X + xx; if (Xo >= 0 && Xo < W) row[Xo] = c; }
        }
    };

    // ---- background (raw lines 16..127): 64x16 tiles, column scan, hscroll
    {
        const int sh = shift_of(stereo::INV_FAR);
        for (int y = Y0; y < 128; ++y) {
            const int row = y >> 3;
            for (int X = 0; X < W; ++X) {
                const int x = (floor_div(X - sh, s) + hscroll_) & 511;
                const uint16_t w = view16_[size_t((x >> 3) * 16 + row) & 0x3ff];
                const int code = (w & 0xff) | ((w & 0x4000) >> 6);
                const int col = (w & 0x3f00) >> 8;
                const int pix = tiles_.tile(uint32_t(code))[(y & 7) * 8 + (x & 7)];
                const uint32_t c = color(0x200 + col * 4 + pix);
                for (int yy = 0; yy < s; ++yy) px[size_t((y - Y0) * s + yy) * W + X] = c;
            }
        }
    }

    // ---- road (raw lines 128..239)
    {
        for (int y = 128; y < Y0 + SCREEN_H; ++y) {
            uint16_t line[256 + 16];
            int xscroll;
            road_line(y, line, xscroll);
            const int sh = shift_of(line_inv_[y]);
            for (int X = 0; X < W; ++X) {
                const int x = floor_div(X - sh, s);
                // outside the drawn line: extend the edge pixel
                const int xc = std::clamp(x, 0, 255);
                const uint32_t c = color(line[xc + xscroll]);
                for (int yy = 0; yy < s; ++yy) px[size_t((y - Y0) * s + yy) * W + X] = c;
            }
        }
    }

    // ---- sprites (MAME zoom_sprite)
    {
        const bool depth = !e.mono();
        for (int i = 0; i < 64; ++i) {
            const uint16_t p0 = sprite16_[0x380 + size_t(i) * 2], p1 = sprite16_[0x381 + size_t(i) * 2];
            const uint16_t s0 = sprite16_[0x780 + size_t(i) * 2], s1 = sprite16_[0x781 + size_t(i) * 2];
            const int sx = (p1 & 0x3ff) - 0x40 + 4;
            const int sy = 512 - (p0 & 0x1ff) + 1;
            const int sizex = (s1 & 0x3f00) >> 8, sizey = (s0 & 0x3f00) >> 8;
            const int code = s0 & 0x7f;
            const bool flipx = (s0 >> 7) & 1, big = (s0 >> 15) & 1;
            int col = s1 & 0x3f;
            if (sy >= 128) col |= 0x40; // 128V input to the palette PROM (as MAME)
            const GfxSet& g = big ? spr_big_ : spr_small_;
            const int gw = big ? 32 : 16;
            const uint8_t* gd = g.tile(uint32_t(code));
            const int offsxor = flipx ? (big ? 0x1f : 0x0f) : 0;
            // depth: where the sprite stands (its lowest line) on the road
            const int foot = (sy + sizey) & 0x1ff;
            float inv = foot >= 128 && foot < 256 ? line_inv_[foot] : stereo::INV_NEAR_BG;
            if (inv <= 0.0f) inv = stereo::INV_NEAR_BG;
            const int sh = depth ? shift_of(inv) : 0;
            for (int y = 0; y <= sizey; ++y) {
                const int yy = (sy + y) & 0x1ff;
                if (yy < Y0 || yy >= Y0 + SCREEN_H) continue;
                int dy = scalelut_[size_t((y << 6) + sizey)] & 0x1f;
                if (!big) dy >>= 1;
                const uint8_t* src = gd + dy * gw;
                int xx = sx & 0x3ff, siz = 0, offs = 0;
                for (int x = big ? 0x40 : 0x20; x > 0; --x) {
                    if (xx < 0x100) {
                        const int pen = src[(offs / 2) ^ offsxor];
                        const int mp = 0x300 + col * 16 + pen;
                        if (pen_ind_[size_t(mp)] != 0x1f) put(xx, yy, sh, color(mp));
                    }
                    ++offs;
                    siz = siz + 1 + sizex;
                    if (siz & 0x40) { siz &= 0x3f; xx = (xx + 1) & 0x3ff; }
                }
            }
        }
    }

    // ---- text layer (32x32, transparent where the colour is 0x2f)
    {
        const int sh = shift_of(e.inv_hud);
        const bool chacl = (latch_ >> 7) & 1;
        for (int y = Y0; y < Y0 + SCREEN_H; ++y) {
            for (int X = 0; X < W; ++X) {
                const int x = floor_div(X - sh, s);
                if (x < 0 || x > 255) continue;
                const int ti = (y >> 3) * 32 + (x >> 3);
                const uint16_t w = alpha16_[size_t(ti)];
                int code = (w & 0xff) | ((w & 0x4000) >> 6);
                int col = (w & 0x3f00) >> 8;
                if (!chacl) { code &= 0xff; col = 0; }
                if (ti >= 32 * 16) col |= 0x40;
                const int pix = chars_.tile(uint32_t(code))[(y & 7) * 8 + (x & 7)];
                const int ind = pen_ind_[size_t(col * 4 + pix)];
                if (ind == 0x2f) continue;
                const uint32_t c = colors_[size_t(ind) & 0x7f];
                for (int yy = 0; yy < s; ++yy) px[size_t((y - Y0) * s + yy) * W + X] = c;
            }
        }
    }
}

} // namespace vp
