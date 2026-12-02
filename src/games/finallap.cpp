#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/finallap.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "core/log.h"
#include "core/state.h"
#include "m6805.h"
#include "video/canvas.h"
#include "video/road_feel.h"

namespace vp {

using L = LoadType;
#include "games/gen/finallap_roms.inc"

static constexpr int SCREEN_W = 288, SCREEN_H = 224, LINES = 264;
static constexpr int M68K_PER_LINE = 768;             // 12.288 MHz, 384 pixel clocks of 6.144 MHz
static constexpr int SND_PER_LINE = 128;              // 2.048 MHz
static constexpr int MCU_PER_LINE = 32;               // 2.048 MHz / 4 instruction cycles
static constexpr float ROAD_ZOOM_CAR = 810.0f;      // road zoom at the player's car (inverse depth 1)
static constexpr double FPS = 49152000.0 / 8 / 384 / LINES;

// ---------------------------------------------------------------------------
// Buses
// ---------------------------------------------------------------------------
struct FinalLap::Bus68 : Bus {
    FinalLap& m;
    int cpu;
    const std::vector<uint8_t>& rom;
    Bus68(FinalLap& g, int c, const std::vector<uint8_t>& r) : m(g), cpu(c), rom(r) {}
    uint16_t read16(uint32_t a) override { return m.read16(cpu, a & 0xfffffe); }
    uint8_t read8(uint32_t a) override
    {
        a &= 0xffffff;
        const uint16_t w = m.read16(cpu, a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override
    {
        a &= 0xffffff;
        if (a < rom.size()) return uint16_t((rom[a] << 8) | rom[a + 1]);
        return read16(a);
    }
    void write16(uint32_t a, uint16_t v) override { m.write16(cpu, a & 0xfffffe, v, 0xffff); }
    void write8(uint32_t a, uint8_t v) override
    {
        a &= 0xffffff;
        if (a & 1) m.write16(cpu, a & ~1u, v, 0x00ff);
        else m.write16(cpu, a, uint16_t(v << 8), 0xff00);
    }
};

struct FinalLap::McuBus : CompatBus {
    FinalLap& m;
    explicit McuBus(FinalLap& g) : m(g) {}
    uint8_t read_byte(uint32_t a) override { return m.mcu_read(uint16_t(a)); }
    void write_byte(uint32_t a, uint8_t v) override { m.mcu_write(uint16_t(a), v); }
};

static inline void combine(uint16_t& d, uint16_t v, uint16_t mask) { d = uint16_t((d & ~mask) | (v & mask)); }

uint16_t FinalLap::read16(int cpu, uint32_t a)
{
    const std::vector<uint8_t>& rom = cpu ? rom_s_ : rom_m_;
    if (a < 0x040000) return a < rom.size() ? uint16_t((rom[a] << 8) | rom[a + 1]) : 0xffff;
    if (a >= 0x100000 && a < 0x140000) {
        const std::vector<uint8_t>& ram = cpu ? ram_s_ : ram_m_;
        const uint32_t o = a - 0x100000;
        return o < ram.size() ? uint16_t((ram[o] << 8) | ram[o + 1]) : 0xffff;
    }
    if (a >= 0x180000 && a < 0x184000) return cpu ? 0xffff : nvram_[(a - 0x180000) >> 1];
    if (a >= 0x1c0000 && a < 0x200000) return c148_r(cpu, a - 0x1c0000);
    if (a >= 0x300000 && a < 0x340000) return prot_r((a - 0x300000) >> 1);
    if (a >= 0x200000 && a < 0x400000) {
        const uint32_t o = a - 0x200000;
        return o + 1 < data_rom_.size() ? uint16_t((data_rom_[o] << 8) | data_rom_[o + 1]) : 0xffff;
    }
    if (a >= 0x400000 && a < 0x420000) return c123_vram_[(a >> 1) & 0x7fff];
    if (a >= 0x420000 && a < 0x420040) return c123_ctrl_[(a >> 1) & 0x1f];
    if (a >= 0x440000 && a < 0x450000) return c116_r(int((a - 0x440000) >> 1));
    if (a >= 0x460000 && a < 0x470000) return dpram_[(a >> 1) & 0x7ff];
    if (a >= 0x480000 && a < 0x484000) return c139_ram_[(a >> 1) & 0x1fff];
    if (a >= 0x4a0000 && a < 0x4a0010) return (a & 0xf) < 2 ? 4 : 0;
    if (a >= 0x800000 && a < 0x810000) return spriteram_[(a >> 1) & 0x7fff];
    if (a == 0x840000) return gfx_ctrl_;
    if (a >= 0x880000 && a < 0x8a0000) return road_[(a >> 1) & 0xffff];
    return 0xffff;
}

void FinalLap::write16(int cpu, uint32_t a, uint16_t v, uint16_t mask)
{
    if (a >= 0x100000 && a < 0x140000) {
        std::vector<uint8_t>& ram = cpu ? ram_s_ : ram_m_;
        const uint32_t o = a - 0x100000;
        if (o >= ram.size()) return;
        if (mask & 0xff00) ram[o] = uint8_t(v >> 8);
        if (mask & 0x00ff) ram[o + 1] = uint8_t(v);
        return;
    }
    const bool lo = (mask & 0x00ff) != 0;
    if (a >= 0x180000 && a < 0x184000) { if (!cpu && lo) nvram_[(a - 0x180000) >> 1] = uint8_t(v); return; }
    if (a >= 0x1c0000 && a < 0x200000) { c148_w(cpu, a - 0x1c0000, v, lo); return; }
    if (a >= 0x400000 && a < 0x420000) { combine(c123_vram_[(a >> 1) & 0x7fff], v, mask); return; }
    if (a >= 0x420000 && a < 0x420040) { combine(c123_ctrl_[(a >> 1) & 0x1f], v, mask); return; }
    if (a >= 0x440000 && a < 0x450000) { if (lo) c116_w(int((a - 0x440000) >> 1), uint8_t(v)); return; }
    if (a >= 0x460000 && a < 0x470000) { if (lo) dpram_[(a >> 1) & 0x7ff] = uint8_t(v); return; }
    if (a >= 0x480000 && a < 0x484000) { combine(c139_ram_[(a >> 1) & 0x1fff], v, mask); return; }
    if (a >= 0x800000 && a < 0x810000) { combine(spriteram_[(a >> 1) & 0x7fff], v, mask); return; }
    if (a == 0x840000) { combine(gfx_ctrl_, v, mask); return; }
    if (a >= 0x880000 && a < 0x8a0000) { combine(road_[(a >> 1) & 0xffff], v, mask); return; }
}

// MAME finallap_prot_r
uint16_t FinalLap::prot_r(uint32_t offset)
{
    static constexpr uint16_t table0[8] = {0x0000, 0x0040, 0x0440, 0x2440, 0x2480, 0xa080, 0x8081, 0x8041};
    static constexpr uint16_t table1[8] = {0x0040, 0x0060, 0x0060, 0x0860, 0x0864, 0x08e4, 0x08e5, 0x08a5};
    switch (offset) {
        case 0: return 0x0101;
        case 1: return 0x3e55;
        case 2: return uint16_t(table1[prot_count_ & 7] >> 8);
        case 3: { const uint16_t d = table1[prot_count_ & 7] & 0xff; prot_count_++; return d; }
        case 0x3fffc / 2: return table0[prot_count_ & 7] & 0xff00;
        case 0x3fffe / 2: { const uint16_t d = uint16_t((table0[prot_count_ & 7] & 0xff) << 8); prot_count_++; return d; }
        default: return 0;
    }
}

// ---------------------------------------------------------------------------
// C148 (MAME namco_c148.cpp)
// ---------------------------------------------------------------------------
void FinalLap::set_level(int cpu, int level, bool on)
{
    if (level <= 0) return;
    (cpu ? cpu_s_ : cpu_m_)->set_line(level, on);
}

uint16_t FinalLap::c148_r(int cpu, uint32_t off)
{
    C148& c = c148_[cpu];
    switch (off >> 13) {
        case 2: return c.bus;
        case 3: return c.cpu;
        case 4: return c.ex;
        case 5: return c.pos;
        case 6: return c.sci;
        case 7: return c.vblank;
        case 11: set_level(cpu, c.cpu, false); return 0;
        case 12: set_level(cpu, c.ex, false); return 0;
        case 13: set_level(cpu, c.pos, false); return 0;
        case 14: set_level(cpu, c.sci, false); return 0;
        case 15: set_level(cpu, c.vblank, false); return 0;
        case 16: return 0x07;   // EEPROM ready etc.
        default: return 0;
    }
}

void FinalLap::c148_w(int cpu, uint32_t off, uint16_t v, bool lo)
{
    C148& c = c148_[cpu];
    const uint8_t d = uint8_t(v & 7);
    auto level_w = [&](uint8_t& lv) { if (!lo) return; set_level(cpu, lv, false); lv = d; };
    switch (off >> 13) {
        case 2: if (lo) c.bus = d; break;
        case 3: level_w(c.cpu); break;
        case 4: level_w(c.ex); break;
        case 5: level_w(c.pos); break;
        case 6: level_w(c.sci); break;
        case 7: level_w(c.vblank); break;
        case 8: set_level(cpu ^ 1, c148_[cpu ^ 1].cpu, true); break;  // CPU IRQ to the other 68000
        case 11: set_level(cpu, c.cpu, false); break;
        case 12: set_level(cpu, c.ex, false); break;
        case 13: set_level(cpu, c.pos, false); break;
        case 14: set_level(cpu, c.sci, false); break;
        case 15: set_level(cpu, c.vblank, false); break;
        case 17: if (!cpu && lo) sound_reset_w(d); break;
        case 18: if (!cpu && lo) system_reset_w(d); break;
        default: break;
    }
}

void FinalLap::sound_reset_w(uint8_t v)
{
    sound_.set_reset_line(!(v & 1));
    if (v & 1) cpu_m_->end_timeslice();
}

void FinalLap::system_reset_w(uint8_t v)
{
    const bool assert = !(v & 1);
    if (slave_reset_ && !assert) cpu_s_->reset();
    slave_reset_ = assert;
    cpu_s_->set_halted(assert);
    if (mcu_reset_ && !assert) {
        mcu_->reset();
        adc_ctrl_ = 0; adc_data_ = 0xaa; adc_complete_ = 0;
    }
    mcu_reset_ = assert;
    if (!assert) cpu_m_->end_timeslice();
}

// ---------------------------------------------------------------------------
// C116 palette / clip / raster registers (MAME namco_c116.cpp)
// ---------------------------------------------------------------------------
uint8_t FinalLap::c116_r(int off) const
{
    off &= 0x7fff;
    switch (off & 0x1800) {
        case 0x0000: return pal_r_[size_t(((off & 0x6000) >> 2) | (off & 0x7ff))];
        case 0x0800: return pal_g_[size_t(((off & 0x6000) >> 2) | (off & 0x7ff))];
        case 0x1000: return pal_b_[size_t(((off & 0x6000) >> 2) | (off & 0x7ff))];
        default: {
            if ((off & 0x180f) > 0x180b) return 0xff; // MAME: fix for finallap boot
            const int reg = (off & 0xf) >> 1;
            return (off & 1) ? uint8_t(c116_regs_[size_t(reg)]) : uint8_t(c116_regs_[size_t(reg)] >> 8);
        }
    }
}

void FinalLap::c116_w(int off, uint8_t v)
{
    off &= 0x7fff;
    const size_t color = size_t(((off & 0x6000) >> 2) | (off & 0x7ff));
    switch (off & 0x1800) {
        case 0x0000: pal_r_[color] = v; break;
        case 0x0800: pal_g_[color] = v; break;
        case 0x1000: pal_b_[color] = v; break;
        default: {
            uint16_t& r = c116_regs_[size_t((off & 0xf) >> 1)];
            r = (off & 1) ? uint16_t((r & 0xff00) | v) : uint16_t((r & 0x00ff) | (v << 8));
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// C65 I/O MCU (MAME namco65.cpp)
// ---------------------------------------------------------------------------
uint8_t FinalLap::mcu_read(uint16_t a)
{
    if (a < 0x40) {
        switch (a) {
            case 0x01: return port_b_;
            case 0x02: return port_c_;
            case 0x03: {
                uint8_t d = 0;
                for (int i = 0; i < 8; ++i) if (an_[i] > 0x7f) d |= uint8_t(1 << i);
                return d;
            }
            case 0x07: return port_h_;
            case 0x10: {
                // ADEF is only cleared after a read from control then from data
                if (adc_complete_ == 2) adc_complete_ = 1;
                return uint8_t((adc_complete_ ? 0x80 : 0) | (adc_ctrl_ & 0x3f));
            }
            case 0x11:
                if (adc_complete_ == 1) adc_complete_ = 0;
                return uint8_t(adc_data_);
            case 0x00: return 0;
            default: return mcu_regs_[a];
        }
    }
    if (a < 0x1c0) return mcu_ram_[a - 0x40];
    if (a < 0x2000) return mcu_int_[a];
    if (a == 0x2000) return dsw_;
    if (a >= 0x3000 && a <= 0x3003) return 0xff;
    if (a >= 0x5000 && a < 0x5800) return dpram_[a & 0x7ff];
    if (a >= 0x8000) return mcu_ext_[a - 0x8000];
    return 0xff;
}

void FinalLap::mcu_write(uint16_t a, uint8_t v)
{
    if (a < 0x40) {
        mcu_regs_[a] = v;
        if (a == 0x10) {
            adc_ctrl_ = v;
            if (v & 0x40) {
                // start of conversion: done at once (as MAME)
                adc_complete_ = 2;
                adc_data_ = an_[(v >> 2) & 7];
                if (v & 0x20) mcu_->pulse_input_line(HD63705_INT_ADCONV);
            }
        }
        return;
    }
    if (a < 0x1c0) { mcu_ram_[a - 0x40] = v; return; }
    if (a >= 0x5000 && a < 0x5800) { dpram_[a & 0x7ff] = v; return; }
}

// ---------------------------------------------------------------------------

FinalLap::FinalLap(int version) : version_(version), fl2_(version >= 2)
{
    static const char* const ids[] = {"finallap", "finalap2", "finalap3"};
    static const char* const titles[] = {"Final Lap (Rev E)", "Final Lap 2", "Final Lap 3 (World, Rev C)"};
    static const char* const years[] = {"1987", "1990", "1992"};
    const int i = std::clamp(version, 1, 3) - 1;
    info_.id = ids[i];
    info_.title = titles[i];
    info_.year = years[i];
    info_.maker = "Namco";
    info_.native_width = SCREEN_W;
    info_.native_height = SCREEN_H;
    info_.refresh = FPS;
}

FinalLap::~FinalLap() = default;

bool FinalLap::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    std::vector<RegionSpec> spec = version_ == 3 ? finalap3_regions() : version_ == 2 ? finalap2_regions() : finallap_regions();
    if (version_ < 3) {
        // the sprite zoom PROM was only dumped from a Final Lap 3 board:
        // use it when finalap3.zip sits in the same folder
        namespace fs = std::filesystem;
        const fs::path p = fs::path(rom_path).parent_path() / "finalap3.zip";
        std::string e;
        if (fs::exists(p) && p != fs::path(rom_path)) roms_.add(p.string(), e);
        spec.push_back({"s2sprite:scalelut", 0x2000, {{"04544191.6r", 0x90db1bf6, 0x2000, 0x0}}, 0x00, true});
    }
    // the C65's internal ROM (MAME namcoc65 device)
    spec.push_back({"c65mcu", 0x2000, {{"sys2mcpu.bin", 0xa342a97e, 0x2000, 0x0000}}});
    if (!roms_.build(spec, err)) return false;
    rom_m_ = roms_.region("maincpu");
    rom_s_ = roms_.region("slave");
    snd_rom_ = roms_.region("audiocpu");
    voices_ = roms_.region("c140");
    data_rom_ = roms_.region("data_rom");
    mcu_int_ = roms_.region("c65mcu");
    mcu_ext_ = roms_.region("c65mcu:external");
    clut_ = roms_.region("c45_road:clut");
    tiles_ = roms_.region("c123tmap");
    masks_ = roms_.region("c123tmap:mask");
    if (roms_.has_region("nvram")) nv_default_ = roms_.region("nvram");
    else nv_default_.clear();

    // sprites (MAME obj_layout): 32x32 8bpp; plane p of pixel x at bit
    // (x / 4) * 32 + p * 4 + (x & 3) of the row, rows 32 bytes apart
    {
        const std::vector<uint8_t>& src = roms_.region("sprite");
        const size_t n = src.size() / 1024;
        spr_.assign(n * 1024, 0);
        for (size_t t = 0; t < n; ++t)
            for (int y = 0; y < 32; ++y) {
                const uint8_t* row = src.data() + t * 1024 + size_t(y) * 32;
                for (int x = 0; x < 32; ++x) {
                    int v = 0;
                    for (int p = 0; p < 8; ++p) {
                        const int bit = (x >> 2) * 32 + p * 4 + (x & 3);
                        if (row[bit >> 3] & (0x80 >> (bit & 7))) v |= 0x80 >> p;
                    }
                    spr_[t * 1024 + size_t(y) * 32 + size_t(x)] = uint8_t(v);
                }
            }
    }
    // sprite zoom table: not dumped from this board (MAME borrows Ordyne's,
    // marked bad). Output row y of a sprite (sizey + 1) rows tall shows
    // source row y * 32 / (sizey + 1); flipped rows count from the bottom.
    // (the real PROM, 04544191.6r, comes with Final Lap 3 and is used when
    // present)
    if (roms_.has_region("s2sprite:scalelut") && roms_.region("s2sprite:scalelut").size() >= scalelut_.size()) {
        const auto& lut = roms_.region("s2sprite:scalelut");
        std::copy_n(lut.begin(), scalelut_.size(), scalelut_.begin());
    } else {
        for (int flip = 0; flip < 2; ++flip)
            for (int y = 0; y < 64; ++y)
                for (int size = 0; size < 64; ++size) {
                    int dy = (y * 32) / (size + 1);
                    if (y > size) dy = 0xff;
                    else if (flip) dy = 31 - dy;
                    scalelut_[size_t(flip * 0x1000 + (y << 6) + size)] = uint8_t(std::min(dy, 0xff));
                }
    }

    ram_m_.assign(0x10000, 0);
    ram_s_.assign(0x40000, 0);
    bus_m_ = std::make_unique<Bus68>(*this, 0, rom_m_);
    bus_s_ = std::make_unique<Bus68>(*this, 1, rom_s_);
    cpu_m_ = std::make_unique<M68000>(*bus_m_, "master");
    cpu_s_ = std::make_unique<M68000>(*bus_s_, "slave");
    mcu_bus_ = std::make_unique<McuBus>(*this);
    mcu_ = std::make_unique<m6805_base_device>(*mcu_bus_);
    sound_.attach(&snd_rom_, &voices_, dpram_.data());
    reset();
    return true;
}

void FinalLap::reset()
{
    std::fill(ram_m_.begin(), ram_m_.end(), 0);
    std::fill(ram_s_.begin(), ram_s_.end(), 0);
    nvram_.fill(0xff);
    if (nv_default_.size() >= nvram_.size()) std::copy_n(nv_default_.begin(), nvram_.size(), nvram_.begin());
    dpram_.fill(0);
    c123_vram_.fill(0);
    c123_ctrl_.fill(0);
    pal_r_.fill(0); pal_g_.fill(0); pal_b_.fill(0);
    c116_regs_.fill(0);
    c139_ram_.fill(0);
    spriteram_.fill(0);
    road_.fill(0);
    gfx_ctrl_ = 0;
    prot_count_ = 0;
    c148_[0] = c148_[1] = C148{};
    mcu_regs_.fill(0);
    mcu_ram_.fill(0);
    adc_ctrl_ = 0; adc_data_ = 0xaa; adc_complete_ = 0;
    line_ = 0;
    mcu_budget_ = 0;
    sound_.reset();
    sound_.set_reset_line(true);
    cpu_m_->reset();
    cpu_s_->reset();
    cpu_s_->set_halted(true);
    slave_reset_ = true;
    mcu_->reset();
    mcu_reset_ = true;
}

void FinalLap::apply_inputs(const Inputs& in)
{
    uint8_t c = 0xff;
    if (in.coin2) c &= ~0x10;
    if (in.coin1) c &= ~0x20;
    if (in.test) c &= ~0x40;
    if (in.service) c &= ~0x80;
    port_c_ = c;
    port_b_ = 0xff;
    uint8_t h = 0xff;
    if (in.gear_high) h &= ~0x20;   // shift lever (low = high gear)
    port_h_ = h;
    dsw_ = 0xff;
    an_[5] = uint8_t(std::clamp(0x80 + int(std::lround(std::clamp(in.steer, -1.0f, 1.0f) * 127.0f)), 1, 255));
    // pedals: MAME ranges 0-0x40 (brake) and 0-0x80 (accelerator); the
    // start button is the accelerator on this cabinet
    float acc = std::clamp(in.accel, 0.0f, 1.0f);
    if (in.start1) acc = 1.0f;
    an_[6] = uint8_t(std::lround(std::clamp(in.brake, 0.0f, 1.0f) * 0x40));
    an_[7] = uint8_t(std::lround(acc * 0x80));
}

void FinalLap::run_frame(const Inputs& in)
{
    apply_inputs(in);
    split_ = -1;
    for (int line = 0; line < LINES; ++line) {
        line_ = line;
        if (line == 200 && !mcu_reset_) mcu_->pulse_input_line(HD63705_INT_IRQ1);
        if (line == 240) {
            if (c148_[0].vblank) cpu_m_->assert_irq(c148_[0].vblank);
            if (c148_[1].vblank) cpu_s_->assert_irq(c148_[1].vblank);
        }
        if (line == posirq_line() && line < SCREEN_H) {
            // MAME draws up to the raster IRQ line with the state at that point
            take_snap(snap_[0]);
            split_ = line;
        }
        if (line == SCREEN_H) take_snap(snap_[1]);
        if (line == posirq_line()) {
            set_level(0, c148_[0].pos, true);
            set_level(1, c148_[1].pos, true);
        }
        // interleave the CPUs in quarter lines (the boards talk through
        // shared RAM)
        for (int q = 0; q < 4; ++q) {
            cpu_m_->run(M68K_PER_LINE / 4);
            if (!slave_reset_) cpu_s_->run(M68K_PER_LINE / 4);
            if (!mcu_reset_) {
                mcu_budget_ += MCU_PER_LINE / 4;
                if (mcu_budget_ > 0) mcu_budget_ -= mcu_->run(mcu_budget_);
            }
            sound_.run(SND_PER_LINE / 4);
        }
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> FinalLap::save_state() const
{
    StateWriter w;
    w.tag(version_ == 3 ? "PS86-FINALAP3-1" : fl2_ ? "PS86-FINALAP2-1" : "PS86-FINALLAP-1");
    w.blob(cpu_m_->save());
    w.blob(cpu_s_->save());
    w.blob(mcu_->save());
    w.blob(sound_.save());
    w.blob(ram_m_);
    w.blob(ram_s_);
    w.put(nvram_); w.put(dpram_); w.put(c123_vram_); w.put(c123_ctrl_);
    w.put(pal_r_); w.put(pal_g_); w.put(pal_b_); w.put(c116_regs_); w.put(c139_ram_);
    w.put(spriteram_); w.put(road_);
    w.put(gfx_ctrl_); w.put(prot_count_); w.put(c148_); w.put(slave_reset_);
    w.put(mcu_regs_); w.put(mcu_ram_); w.put(adc_ctrl_); w.put(adc_data_); w.put(adc_complete_); w.put(mcu_reset_);
    w.put(mcu_budget_);
    return w.data;
}

bool FinalLap::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect(version_ == 3 ? "PS86-FINALAP3-1" : fl2_ ? "PS86-FINALAP2-1" : "PS86-FINALLAP-1");
    std::vector<uint8_t> cm, cs, mc, snd, rm, rs;
    r.blob(cm); r.blob(cs); r.blob(mc); r.blob(snd); r.blob(rm); r.blob(rs);
    if (!r.ok || rm.size() != ram_m_.size() || rs.size() != ram_s_.size()) return false;
    r.get(nvram_); r.get(dpram_); r.get(c123_vram_); r.get(c123_ctrl_);
    r.get(pal_r_); r.get(pal_g_); r.get(pal_b_); r.get(c116_regs_); r.get(c139_ram_);
    r.get(spriteram_); r.get(road_);
    r.get(gfx_ctrl_); r.get(prot_count_); r.get(c148_); r.get(slave_reset_);
    r.get(mcu_regs_); r.get(mcu_ram_); r.get(adc_ctrl_); r.get(adc_data_); r.get(adc_complete_); r.get(mcu_reset_);
    r.get(mcu_budget_);
    if (!r.ok || !cpu_m_->load(cm) || !cpu_s_->load(cs) || !mcu_->load(mc) || !sound_.load(snd)) return false;
    ram_m_ = rm;
    ram_s_ = rs;
    return true;
}

// ---------------------------------------------------------------------------
// Video snapshots. The game splits the screen with the C116 raster IRQ:
// the HUD (mirrors, map) above the split and the race view below use
// different scroll, sprite bank and palette settings. As MAME's partial
// updates, the top is drawn with the state at the split line and the rest
// with the state at the end of the visible area.
// ---------------------------------------------------------------------------
void FinalLap::take_snap(Snap& sn) const
{
    sn.vram = c123_vram_;
    sn.ctrl = c123_ctrl_;
    for (size_t i = 0; i < sn.rgb.size(); ++i)
        sn.rgb[i] = 0xff000000u | (uint32_t(pal_b_[i]) << 16) | (uint32_t(pal_g_[i]) << 8) | pal_r_[i];
    sn.regs = c116_regs_;
    sn.spriteram = spriteram_;
    sn.road = road_;
    sn.gfx_ctrl = gfx_ctrl_;
}

// Sprites (MAME namcos2_sprite_device::draw_sprites)
void FinalLap::list_sprites(const Snap& sn, std::vector<Sprite>& out) const
{
    out.clear();
    const int offset = (sn.gfx_ctrl & 0x000f) * (128 * 4);
    const uint32_t nspr = uint32_t(spr_.size() / 1024);
    for (int loop = 0; loop < 128; ++loop) {
        const uint16_t w0 = sn.spriteram[size_t(offset + loop * 4 + 0)];
        const uint16_t w1 = sn.spriteram[size_t(offset + loop * 4 + 1)];
        const uint16_t w2 = sn.spriteram[size_t(offset + loop * 4 + 2)];
        const uint16_t w3 = sn.spriteram[size_t(offset + loop * 4 + 3)];
        Sprite s{};
        s.sizey = (w0 >> 10) & 0x3f;
        s.sizex = (w3 >> 10) & 0x3f;
        if (!s.sizey || !s.sizex) continue;
        if (fl2_) { s.code = (w1 >> 2) & 0x0fff; s.big = (w0 >> 9) & 1; }
        else { s.code = (w1 >> 2) & 0x07ff; s.big = (w1 >> 13) & 1; } // older sprite board
        if (nspr) s.code %= nspr;
        s.pri = w3 & 0xf;
        s.color = (w3 >> 4) & 0xf;
        s.y = (0x1ff - (w0 & 0x1ff)) - 0x50 + 0x02;
        s.x = (w2 & 0x07ff) - 0x50 + 0x07;
        s.flipy = (w1 >> 15) & 1;
        s.flipx = (w1 >> 14) & 1;
        s.quad = w1 & 3;
        s.index = loop;
        // screen wrap: x is 11 bits, y 9 bits
        s.x &= 0x7ff;
        if (s.x >= 0x400) s.x -= 0x800;
        s.y &= 0x1ff;
        if (s.y >= 0x180) s.y -= 0x200;
        out.push_back(s);
    }
}

void FinalLap::dump_sprites(FILE* f) const
{
    for (int part = 0; part < 2; ++part) {
        std::fprintf(f, " part %d (lines %d..%d)\n", part, part ? split_ + 1 : 0, part ? SCREEN_H - 1 : split_);
        std::vector<Sprite> v;
        list_sprites(snap_[part], v);
        for (const auto& s : v) {
            const int bottom = std::clamp(s.y + s.sizey, 0, SCREEN_H - 1);
            std::fprintf(f, "  ground inv %.3f  spr %3d x %4d y %4d sx %2d sy %2d code %4x col %x pri %x %s%s%s q%d\n",
                         double(line_inv_[bottom]), s.index, s.x, s.y, s.sizex, s.sizey, s.code, s.color, s.pri,
                         s.big ? "32 " : "16 ", s.flipx ? "fx " : "", s.flipy ? "fy " : "", s.quad);
        }
    }
}

void FinalLap::dump_road(FILE* f) const
{
    std::fprintf(f, "split %d\n", split_);
    for (int part = 0; part < 2; ++part) {
        const Snap& sn = snap_[part];
        std::fprintf(f, "part %d gfx_ctrl %04x c116:", part, sn.gfx_ctrl);
        for (int i = 0; i < 8; ++i) std::fprintf(f, " %04x", sn.regs[size_t(i)]);
        std::fprintf(f, "\nc123:");
        for (int i = 0; i < 0x20; ++i) std::fprintf(f, " %04x", sn.ctrl[size_t(i)]);
        std::fprintf(f, "\n");
    }
    std::fprintf(f, "c148 m: cpu %d ex %d pos %d sci %d vbl %d   s: cpu %d ex %d pos %d sci %d vbl %d  slave %s mcu %s snd %s\n",
                 c148_[0].cpu, c148_[0].ex, c148_[0].pos, c148_[0].sci, c148_[0].vblank, c148_[1].cpu, c148_[1].ex,
                 c148_[1].pos, c148_[1].sci, c148_[1].vblank, slave_reset_ ? "reset" : "run", mcu_reset_ ? "reset" : "run",
                 sound_.in_reset() ? "reset" : "run");
    std::fprintf(f, "pc m %06x s %06x mcu %04x\n", cpu_m_->pc(), cpu_s_->pc(), mcu_->pc());
    for (int y = 0; y < SCREEN_H; y += 4) {
        const uint16_t* lr = snap_[y > split_ ? 1 : 0].road.data() + 0xfd00;
        std::fprintf(f, "  line %3d  x %04x src %04x zoom %04x inv %.3f\n", y, lr[y + 15], lr[0x100 + y + 15], lr[0x200 + y + 15],
                     double(line_inv_[y]));
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
float FinalLap::road_line_inv(const Snap& sn, int y) const
{
    const uint16_t* lr = sn.road.data() + 0xfd00;
    const int zoom = lr[0x200 + y + 15] & 0x3ff;
    if (zoom < 8) return 0.0f;
    // the road is 704 * zoom / 1024 pixels wide: proportional to inverse
    // depth. Calibrated so the player's car is at 1.
    return float(zoom) / ROAD_ZOOM_CAR;
}

void FinalLap::begin_render(const stereo::Settings&)
{
    road_active_ = false;
    for (int y = 0; y < SCREEN_H; ++y) {
        line_inv_[y] = road_line_inv(snap_[y > split_ ? 1 : 0], y);
        // the race view (below the HUD) decides whether the frame is 3D
        if (line_inv_[y] > 0.0f && y > split_) road_active_ = true;
    }
    horizon_inv_ = stereo::INV_NEAR_BG;
    for (int y = split_ + 1; y < SCREEN_H; ++y)
        if (line_inv_[y] > 0.0f) { horizon_inv_ = std::max(stereo::INV_NEAR_BG, line_inv_[y]); break; }
    list_sprites(snap_[0], frame_sprites_[0]);
    list_sprites(snap_[1], frame_sprites_[1]);
    fb_ = Feedback{};
    if (road_active_) {
        // road surface: grey tarmac, white lines and red / white kerbs (not
        // the green grass or the sand run-off)
        const Snap& sn = snap_[1];
        const uint16_t* lr = sn.road.data() + 0xfd00;
        road_feel(SCREEN_H, 144.0f, float(SCREEN_W),
                  [&](int y, float& l, float& r) {
                      if (y <= split_) return false;
                      const uint32_t zoomx = lr[0x200 + y + 15] & 0x3ff;
                      if (zoomx < 8) return false;
                      const uint32_t dsx = (1024u << 16) / zoomx;
                      int screenx = lr[y + 15] & 0xfff;
                      if (screenx & 0x800) screenx -= 0x1000;
                      screenx -= 72;
                      const uint32_t srcy = lr[0x100 + y + 15] + lr[0x1ff];
                      const int npx = int((44u * 16u << 16) / dsx);
                      return longest_run(SCREEN_W, [&](int x) {
                          if (x < screenx || x >= screenx + npx) return false;
                          const uint32_t c = sn.rgb[road_pen(sn, uint32_t(x - screenx) * dsx, srcy)];
                          const int R = c & 0xff, G = (c >> 8) & 0xff, B = (c >> 16) & 0xff;
                          const bool grey = std::abs(R - G) < 40 && std::abs(G - B) < 40;
                          const bool kerb = R > G + 60 && R > B + 60;
                          return grey || kerb;
                      }, l, r);
                  },
                  [&](int y) { return y > split_ ? line_inv_[y] : 0.0f; }, fb_);
    }
}

uint16_t FinalLap::road_pen(const Snap& sn, uint32_t sx16, uint32_t srcy) const
{
    const uint32_t pxl = (sx16 >> 16) & 1023, py = srcy & 8191;
    const uint16_t t = sn.road[size_t((py >> 4) * 64 + (pxl >> 4))];
    const int tile = t & 0x3ff, color = t >> 10;
    const uint16_t* tw = sn.road.data() + 0x8000 + size_t(tile) * 32 + size_t(py & 15) * 2;
    const int xx = int(pxl & 15);
    const uint16_t wv = tw[xx >> 3];
    const int b = 7 - (xx & 7);
    const int pix = (((wv >> 8) >> b) & 1) << 1 | ((wv >> b) & 1);
    return uint16_t(0xf00 | clut_[size_t((color * 4 + pix) & 0xff)]);
}

std::string FinalLap::stereo_debug() const
{
    char b[80];
    std::snprintf(b, sizeof b, "road active=%d split=%d", road_active_ ? 1 : 0, split_);
    return b;
}

Feedback FinalLap::feedback() const
{
    Feedback f = fb_;
    if (road_active_) {
        // master RAM word 0x100028: speed, 61.8 per km/h (matches the HUD)
        f.speed_kmh = float((ram_m_[0x28] << 8) | ram_m_[0x29]) / 61.8f;
        f.top_kmh = 320.0f;
    }
    return f;
}

void FinalLap::render(const RenderOptions& opt, Image& out)
{
    const int s = std::clamp(opt.scale, 1, 16);
    const int W = SCREEN_W * s, H = SCREEN_H * s;
    out.resize(W, H);
    // indexed frame + priority, as MAME's bitmap_ind16 / priority bitmap
    static thread_local std::vector<uint16_t> pen, spr;
    static thread_local std::vector<uint8_t> pri;
    pen.assign(size_t(W) * H, 0x2000);       // 0x2000: black pen
    pri.assign(size_t(W) * H, 0);
    uint32_t* px = out.px.data();
    for (int part = 0; part < 2; ++part) {
        const int ry0 = part ? split_ + 1 : 0, ry1 = part ? SCREEN_H - 1 : split_;
        if (ry1 < ry0) continue;
        render_part(opt, s, snap_[part], frame_sprites_[part], ry0, ry1, part == 1, pen, pri, spr);
        const auto& rgb = snap_[part].rgb;
        for (size_t i = size_t(ry0) * s * W; i < size_t(ry1 + 1) * s * W; ++i) px[i] = pen[i] >= 0x2000 ? 0xff000000u : rgb[pen[i]];
    }
}

void FinalLap::render_part(const RenderOptions& opt, int s, const Snap& sn, const std::vector<Sprite>& sprites, int ry0, int ry1,
                           bool view, std::vector<uint16_t>& pen, std::vector<uint8_t>& pri, std::vector<uint16_t>& spr) const
{
    const int W = SCREEN_W * s;
    // the HUD part stays flat (it sits at the HUD depth as a whole)
    const stereo::Eye e = road_active_ ? opt.eye : stereo::Eye{};
    auto shift_of = [&](float inv) { return e.shift_px(inv, s); };
    const int hud_shift = shift_of(e.inv_hud);

    // clip window (C116 registers 0-3), limited to this part
    const int cx0 = std::max(0, int(sn.regs[0]) - 0x4a), cx1 = std::min(SCREEN_W - 1, int(sn.regs[1]) - 0x4a - 1);
    const int cy0 = std::max(ry0, int(sn.regs[2]) - 0x21), cy1 = std::min(ry1, int(sn.regs[3]) - 0x21 - 1);
    if (cx1 < cx0 || cy1 < cy0) return;
    const int X0 = cx0 * s, X1 = (cx1 + 1) * s, Y0 = cy0 * s, Y1 = (cy1 + 1) * s;

    // ---- C123 tilemaps (MAME namco_c123tmap_device)
    const bool fl2 = fl2_;
    const size_t ntiles = tiles_.size() / 64, nmasks = masks_.size() / 8;
    auto draw_layer = [&](int i, int prival, int shift) {
        const bool fixed = i >= 4;
        int sx = 0, sy = 0;
        if (!fixed) {
            static const int adj[4] = {4, 2, 1, 0};
            sx = (sn.ctrl[size_t(i * 4 + 1)] & 0x1ff) + 44 + adj[i];
            sy = (sn.ctrl[size_t(i * 4 + 3)] & 0x1ff) + 24;
        }
        const int palbase = 0x1000 + ((sn.ctrl[size_t(0x18 + i)] & 7) << 8);
        // one output row per native line (copied to the others at the end);
        // each native pixel fills s output pixels
        const int xa = floor_div(X0 - shift, s), xb = floor_div(X1 - 1 - shift, s);
        for (int Y = Y0; Y < Y1; Y += s) {
            const int y = Y / s;
            uint16_t* prow = pen.data() + size_t(Y) * W;
            uint8_t* qrow = pri.data() + size_t(Y) * W;
            for (int x = xa; x <= xb; ++x) {
                int tx, ty;
                uint16_t code;
                if (fixed) {
                    if (x < 0 || x >= 288) continue;
                    tx = x; ty = y;
                    code = sn.vram[size_t((i == 4 ? 0x4008 : 0x4408) + (ty >> 3) * 36 + (tx >> 3))];
                } else {
                    tx = (x + sx) & 511; ty = (y + sy) & 511;
                    code = sn.vram[size_t(i * 0x1000 + (ty >> 3) * 64 + (tx >> 3))];
                }
                const size_t m = size_t(code) % std::max<size_t>(nmasks, 1);
                if (!(masks_[m * 8 + size_t(ty & 7)] & (0x80 >> (tx & 7)))) continue;
                uint32_t tile;
                if (fl2) tile = ((code >> 13) & 1) << 14 | ((code >> 12) & 1) << 13 | ((code >> 11) & 1) << 12 | ((code >> 14) & 1) << 11 | (code & 0x7ff);
                else tile = ((code >> 13) & 1) << 15 | ((code >> 12) & 1) << 14 | ((code >> 11) & 1) << 13 | ((code >> 15) & 1) << 12 |
                            ((code >> 14) & 1) << 11 | (code & 0x7ff);
                tile %= uint32_t(std::max<size_t>(ntiles, 1));
                const uint16_t pv = uint16_t(palbase + tiles_[size_t(tile) * 64 + size_t(ty & 7) * 8 + size_t(tx & 7)]);
                const int Xs = std::max(X0, x * s + shift), Xe = std::min(X1, x * s + shift + s);
                for (int X = Xs; X < Xe; ++X) { prow[X] = pv; qrow[X] = uint8_t(prival); }
            }
        }
    };

    // ---- C45 road (MAME namco_c45_road_device::draw)
    const uint16_t* lr = sn.road.data() + 0xfd00;
    const uint32_t yscroll = lr[0x1ff];
    auto draw_road = [&](int prio) {
        for (int y = cy0; y <= cy1; ++y) {
            int screenx = lr[y + 15];
            if (prio != ((screenx & 0xf000) >> 12)) continue;
            const uint32_t zoomx = lr[0x200 + y + 15] & 0x3ff;
            if (!zoomx) continue;
            const uint32_t sourcey = lr[0x100 + y + 15] + yscroll;
            const uint32_t dsourcex = (1024u << 16) / zoomx;
            if (!dsourcex) continue;
            screenx = (screenx & 0x0fff);
            if (screenx & 0x800) screenx -= 0x1000;
            screenx += -72;
            const int numpixels = int((44u * 16u << 16) / dsourcex);
            const int shift = view ? shift_of(line_inv_[y]) : hud_shift;
            const int64_t XA = int64_t(screenx) * s + shift, XB = int64_t(screenx + numpixels) * s + shift;
            {
                const int Y = y * s;
                uint16_t* prow = pen.data() + size_t(Y) * W;
                uint8_t* qrow = pri.data() + size_t(Y) * W;
                const int64_t XS = std::max<int64_t>(XA, X0), XE = std::min<int64_t>(XB, X1);
                // source position in 16.16, stepped by dsourcex / s per output pixel
                uint64_t acc = uint64_t(XS - XA) * dsourcex;
                for (int64_t X = XS; X < XE; ++X, acc += dsourcex) {
                    prow[X] = road_pen(sn, uint32_t(acc / uint32_t(s)), sourcey);
                    qrow[X] = uint8_t(prio);
                }
            }
        }
    };

    for (int p = 0; p < 16; ++p) {
        if (!(p & 1))
            for (int i = 0; i < 6; ++i) {
                const uint16_t c = sn.ctrl[size_t(0x10 + i)];
                if ((c & 8) || (c & 7) != p / 2) continue;
                draw_layer(i, p, view ? shift_of(layer_inv(i)) : hud_shift);
            }
        draw_road(p);
    }

    // ---- sprites: drawn in list order into their own buffer, then mixed
    spr.assign(pen.size(), 0xffff);
    for (const Sprite& sp : sprites) {
        int shift = hud_shift;
        if (view) {
            const int bottom = std::clamp(sp.y + sp.sizey, 0, SCREEN_H - 1);
            float inv = line_inv_[bottom];
            if (inv <= 0.0f) inv = horizon_inv_;
            shift = shift_of(inv);
        }
        const int gw = sp.big ? 32 : 16, gh = gw;
        const int ox = sp.big ? 0 : ((sp.quad & 1) ? 16 : 0), oy = sp.big ? 0 : ((sp.quad & 2) ? 16 : 0);
        const uint8_t* g = spr_.data() + size_t(sp.code) * 1024;
        const int n = sp.sizex + 1;
        const int lutbank = (sp.flipy ? 0x1000 : 0) | sp.sizey;
        const int steps = gw * 2;
        const int wpx = ((steps - 1) * n) / 64 + 1;   // native pixels covered
        const int pal = sp.color * 256;
        const uint16_t tag = uint16_t(sp.pri << 12);
        const int64_t XA = int64_t(sp.x) * s + shift;
        const int64_t XS = std::max<int64_t>(XA, X0), XE = std::min<int64_t>(XA + int64_t(wpx) * s, X1);
        if (XS >= XE) continue;
        for (int y = 0; y <= sp.sizey; ++y) {
            const int yy = sp.y + y;
            if (yy < cy0 || yy > cy1) continue;
            int dy = scalelut_[size_t(lutbank | (y << 6))];
            if (dy > 0x1f) continue;
            if (gh < 32) dy >>= 1;
            const uint8_t* src = g + size_t(oy + dy) * 32 + size_t(ox);
            {
                const int Y = yy * s;
                uint16_t* srow = spr.data() + size_t(Y) * W;
                for (int64_t X = XS; X < XE; ++X) {
                    // the last half-pixel step landing on this spot wins
                    const int64_t u = (X + 1 - XA) * 64;
                    int64_t k = (u + int64_t(n) * s - 1) / (int64_t(n) * s) - 1;
                    if (k < 0) k = 0;
                    if (k >= steps) k = steps - 1;
                    int col = int(k >> 1);
                    if (sp.flipx) col = gw - 1 - col;
                    const uint8_t c = src[col];
                    if (c != 0xff) srow[X] = uint16_t(tag | ((pal + c) & 0xfff));
                }
            }
        }
    }
    // mix (MAME metlhawk_state::sprite_mix_callback_ns2)
    for (int Y = Y0; Y < Y1; Y += s)
    for (size_t i = size_t(Y) * W; i < size_t(Y + 1) * W; ++i) {
        const uint16_t sv = spr[i];
        if (sv == 0xffff) continue;
        const int sp_pri = sv >> 12;
        if (pri[i] > sp_pri) continue;
        const uint16_t src = sv & 0xfff;
        if (src == 0xffe) {
            if (pen[i] != 0x2000 && (pen[i] & 0x1000)) pen[i] |= 0x800;
            else pen[i] = 0x2000;
        } else {
            pen[i] = src;
        }
        pri[i] = uint8_t(sp_pri);
    }
    for (int Y = Y0; Y < Y1; Y += s)
        for (int k = 1; k < s; ++k)
            std::memcpy(pen.data() + size_t(Y + k) * W, pen.data() + size_t(Y) * W, size_t(W) * sizeof(uint16_t));
}

} // namespace vp
