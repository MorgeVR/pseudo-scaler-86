#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/wecleman.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/log.h"
#include "core/state.h"
#include "video/canvas.h"
#include "video/road_feel.h"

namespace vp {

using taitoz::Mem16;
using L = LoadType;

// ---------------------------------------------------------------------------
// ROM set: MAME 'wecleman' (v2.01) or 'weclemana' (v2.00); they differ only
// in the first two program ROMs
// ---------------------------------------------------------------------------
static std::vector<RegionSpec> wec_regions(bool v200)
{
    std::vector<RegionSpec> r = {
        {"maincpu", 0x40000, {
            v200 ? RomLoad{"602f08.17h", 0x493b79d3, 0x10000, 0x00000, L::Even16} : RomLoad{"602g08.17h", 0x2edf468c, 0x10000, 0x00000, L::Even16},
            v200 ? RomLoad{"602f11.23h", 0x6bb4f1fa, 0x10000, 0x00001, L::Even16} : RomLoad{"602g11.23h", 0xca5ecb25, 0x10000, 0x00001, L::Even16},
            {"602a09.18h", 0x8a9d756f, 0x10000, 0x20000, L::Even16},
            {"602a10.22h", 0x569f5001, 0x10000, 0x20001, L::Even16}}},
        {"sub", 0x10000, {
            {"602a06.18a", 0xe12c0d11, 0x8000, 0x0000, L::Even16},
            {"602a07.20a", 0x47968e51, 0x8000, 0x0001, L::Even16}}},
        {"audiocpu", 0x10000, {{"602a01.6d", 0xdeafe5f1, 0x8000, 0, L::Bytes}}},
        {"sprites", 0x400000, {
            {"602a25.12e", 0x0eacf1f9, 0x20000, 0x000000}, {"602a26.14e", 0x2182edaf, 0x20000, 0x020000},
            {"602a27.15e", 0xb22f08e9, 0x20000, 0x040000}, {"602a28.17e", 0x5f6741fa, 0x20000, 0x060000},
            {"602a21.6e", 0x8cab34f1, 0x20000, 0x080000},  {"602a22.7e", 0xe40303cb, 0x20000, 0x0a0000},
            {"602a23.9e", 0x75077681, 0x20000, 0x0c0000},  {"602a24.10e", 0x583dadad, 0x20000, 0x0e0000},
            {"602a17.12c", 0x31612199, 0x20000, 0x100000}, {"602a18.14c", 0x3f061a67, 0x20000, 0x120000},
            {"602a19.15c", 0x5915dbc5, 0x20000, 0x140000}, {"602a20.17c", 0xf87e4ef5, 0x20000, 0x160000},
            {"602a13.6c", 0x5d3589b8, 0x20000, 0x180000},  {"602a14.7c", 0xe3a75f6c, 0x20000, 0x1a0000},
            {"602a15.9c", 0x0d493c9f, 0x20000, 0x1c0000},  {"602a16.10c", 0xb08770b3, 0x20000, 0x1e0000}}},
        {"layers", 0x18000, {
            {"602a31.26g", 0x01fa40dd, 0x8000, 0x00000}, {"602a30.24g", 0xbe5c4138, 0x8000, 0x08000},
            {"602a29.23g", 0xf1a8d33e, 0x8000, 0x10000}}},
        {"road", 0xc000, {{"602a04.11e", 0xade9f359, 0x8000, 0x0000}, {"602a05.13e", 0xf22b7f2b, 0x4000, 0x8000}}},
        {"k007232", 0x40000, {{"602a03.10a", 0x31392b01, 0x20000, 0x00000}, {"602a02.8a", 0xe2be10ae, 0x20000, 0x20000}}},
    };
    return r;
}

// MAME wecleman_state::bitswap: new[i] = old[i with its low 21 address bits
// taken from 'bits' (bit 20 first)]
static void address_swap(std::vector<uint8_t>& d, const int (&bits)[21])
{
    const std::vector<uint8_t> src = d;
    const size_t n = d.size();
    for (size_t i = 0; i < n; ++i) {
        size_t a = i & ~size_t(0x1fffff);
        for (int b = 0; b < 21; ++b) a |= ((i >> bits[b]) & 1) << (20 - b);
        d[i] = a < n ? src[a] : 0;
    }
}

static const GfxLayout layer_layout = {
    8, 8, 3,
    {0, 0x8000 * 8, 0x8000 * 8 * 2},
    {0, 7, 6, 5, 4, 3, 2, 1},
    {0 * 8, 1 * 8, 2 * 8, 3 * 8, 4 * 8, 5 * 8, 6 * 8, 7 * 8},
    8 * 8};

static GfxLayout road_layout()
{
    GfxLayout l{64, 1, 3, {0x4000 * 8 * 2, 0x4000 * 8 * 1, 0}, {}, {0}, 64};
    for (int g = 0; g < 8; ++g) {
        const int base = (g & 3) * 8 + (g >> 2) * 32;
        static const int o[8] = {0, 7, 6, 5, 4, 3, 2, 1};
        for (int k = 0; k < 8; ++k) l.x_offsets.push_back(uint32_t(base + o[k]));
    }
    return l;
}

static constexpr int SCREEN_W = 320, SCREEN_H = 224, PAD = 8;
static constexpr int CPU_CLOCK = 10000000, FPS = 60, LINES = 256;
static constexpr int SPR_OFFS_X = -0xbc, SPR_OFFS_Y = 1;   // screen coordinates (MAME adds the 8-pixel pad)
static constexpr int BLEND_STEPS = 16, BLEND_MAX = BLEND_STEPS * 0x20 - 1, BLEND_INC = 1, BLEND_DEC = -8;

// ---------------------------------------------------------------------------
// Buses
// ---------------------------------------------------------------------------
struct WecLeMans::BusMain : Bus {
    WecLeMans& m;
    explicit BusMain(WecLeMans& g) : m(g) {}
    uint16_t read16(uint32_t a) override { return m.main_read16(a & 0xfffffe); }
    uint8_t read8(uint32_t a) override
    {
        a &= 0xffffff;
        if (a == 0x140021) { // ADC0804: read the result, clear INTR
            m.adc_intr_ = false;
            return m.adc_result_;
        }
        const uint16_t w = m.main_read16(a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override
    {
        a &= 0xffffff;
        if (a < m.rom_a_.size()) return uint16_t((m.rom_a_[a] << 8) | m.rom_a_[a + 1]);
        return read16(a);
    }
    void write16(uint32_t a, uint16_t v) override { m.main_write16(a & 0xfffffe, v); }
    void write8(uint32_t a, uint8_t v) override
    {
        a &= 0xffffff;
        // byte writes to plain memory
        auto mem = [&](Mem16& mm, uint32_t base) { mm.w8(a - base, v); };
        if (a >= 0x040000 && a < 0x044000) {
            mem(m.ram_, 0x040000);
            if ((a & ~1u) == 0x040494 && (a & 1)) m.main_write16(0x040494, m.ram_.r16(0x494)); // video status (cloud)
            return;
        }
        if (a >= 0x124000 && a < 0x128000) { mem(m.shared_, 0x124000); return; }
        if (a >= 0x130000 && a < 0x131000) { mem(m.spriteram_, 0x130000); return; }
        if (a >= 0x100000 && a < 0x104000) { mem(m.page_, 0x100000); return; }
        if (a >= 0x108000 && a < 0x109000) { mem(m.txt_, 0x108000); return; }
        if (a >= 0x110000 && a < 0x111000) { mem(m.pal_, 0x110000); return; }
        if (a >= 0x080000 && a < 0x080012) {
            uint16_t& r = m.blit_regs_[(a - 0x080000) >> 1];
            r = (a & 1) ? uint16_t((r & 0xff00) | v) : uint16_t((r & 0x00ff) | (v << 8));
            if (a == 0x080010) m.blit(); // the high byte of 80010 starts a blit
            return;
        }
        if (a == 0x140001) { m.sound_.latch_w(v); return; }
        if (a == 0x140003) { m.selected_ip_ = v; return; }
        if (a == 0x140005) { m.irqctrl_w(v); return; }
        if (a == 0x140021) { m.adc_intr_ = false; m.adc_countdown_ = 1141; return; } // 73 ADC clocks at 640 kHz
        if (a == 0x140031) { m.vibration_ = v; return; }
        if (a >= 0x060000 && a < 0x060006) {
            const int o = int((a - 0x060000) >> 1);
            uint16_t cur = m.prot_[o];
            cur = (a & 1) ? uint16_t((cur & 0xff00) | v) : uint16_t((cur & 0x00ff) | (v << 8));
            m.main_write16(a & ~1u, cur);
            return;
        }
    }
};

struct WecLeMans::BusSub : Bus {
    WecLeMans& m;
    explicit BusSub(WecLeMans& g) : m(g) {}
    uint16_t read16(uint32_t a) override
    {
        a &= 0xfffffe;
        if (a < 0x10000) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        if (a >= 0x060000 && a < 0x061000) return m.road_ram_.r16(a - 0x060000);
        if (a >= 0x070000 && a < 0x074000) return m.shared_.r16(a - 0x070000);
        return 0;
    }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = read16(a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override { return read16(a); }
    void write16(uint32_t a, uint16_t v) override
    {
        a &= 0xfffffe;
        if (a >= 0x060000 && a < 0x061000) m.road_ram_.w16(a - 0x060000, v);
        else if (a >= 0x070000 && a < 0x074000) m.shared_.w16(a - 0x070000, v);
    }
    void write8(uint32_t a, uint8_t v) override
    {
        a &= 0xffffff;
        if (a >= 0x060000 && a < 0x061000) m.road_ram_.w8(a - 0x060000, v);
        else if (a >= 0x070000 && a < 0x074000) m.shared_.w8(a - 0x070000, v);
    }
};

uint16_t WecLeMans::main_read16(uint32_t a)
{
    if (a < rom_a_.size()) return uint16_t((rom_a_[a] << 8) | rom_a_[a + 1]);
    if (a >= 0x040000 && a < 0x044000) return ram_.r16(a - 0x040000);
    if (a >= 0x124000 && a < 0x128000) return shared_.r16(a - 0x124000);
    if (a >= 0x130000 && a < 0x131000) return spriteram_.r16(a - 0x130000);
    if (a >= 0x100000 && a < 0x104000) return page_.r16(a - 0x100000);
    if (a >= 0x108000 && a < 0x109000) return txt_.r16(a - 0x108000);
    if (a >= 0x110000 && a < 0x111000) return pal_.r16(a - 0x110000);
    if (a >= 0x080000 && a < 0x080012) return blit_regs_[(a - 0x080000) >> 1];
    if (a == 0x060006) {
        // protection: blends two 12-bit colours (MAME wecleman_protection_r)
        const int blend = prot_[2] & 0x3ff;
        const int d0 = prot_[0], d1 = prot_[1];
        int r0 = d0 & 0xf, g0 = d0 & 0xf0, b0 = d0 & 0xf00;
        int r1 = (d1 & 0xf) - r0, g1 = (d1 & 0xf0) - g0, b1 = (d1 & 0xf00) - b0;
        r0 += (r1 * blend) >> 10;
        g0 += (g1 * blend) >> 10;
        b0 += (b1 * blend) >> 10;
        return uint16_t(r0 | (g0 & 0xf0) | (b0 & 0xf00));
    }
    if (a == 0x140010) return in0_;
    if (a == 0x140012) return uint16_t((in1_ & ~0x08) | (adc_intr_ ? 0 : 0x08)); // ADC INTR (active low)
    if (a == 0x140014) return dswa_;
    if (a == 0x140016) return dswb_;
    if (a == 0x140020) { adc_intr_ = false; return adc_result_; }
    return 0;
}

void WecLeMans::main_write16(uint32_t a, uint16_t v)
{
    if (a >= 0x040000 && a < 0x044000) {
        ram_.w16(a - 0x040000, v);
        if (a == 0x040494) {
            // video status (MAME wecleman_videostatus_w): starts the cloud
            // transition between stages
            if ((v & 0x7f) == 0 && !cloud_ds_) cloud_ds_ = BLEND_INC;
            else if ((v & 0x7f) == 1 && !cloud_visible_) {
                ram_.w16(0x494, uint16_t(v ^ 1));
                cloud_ds_ = BLEND_DEC;
                cloud_visible_ = true;
            }
        }
        return;
    }
    if (a >= 0x124000 && a < 0x128000) { shared_.w16(a - 0x124000, v); return; }
    if (a >= 0x130000 && a < 0x131000) { spriteram_.w16(a - 0x130000, v); return; }
    if (a >= 0x100000 && a < 0x104000) { page_.w16(a - 0x100000, v); return; }
    if (a >= 0x108000 && a < 0x109000) { txt_.w16(a - 0x108000, v); return; }
    if (a >= 0x110000 && a < 0x111000) { pal_.w16(a - 0x110000, v); return; }
    if (a >= 0x080000 && a < 0x080012) {
        blit_regs_[(a - 0x080000) >> 1] = v;
        if (a == 0x080010) blit();
        return;
    }
    if (a >= 0x060000 && a < 0x060006) {
        const int o = int((a - 0x060000) >> 1);
        if (o == 2) prot_state_ = (v & 0x2000) != 0;
        if (!prot_state_) prot_[o] = v;
        return;
    }
    if (a == 0x140000) { sound_.latch_w(uint8_t(v)); return; }
    if (a == 0x140002) { selected_ip_ = uint8_t(v); return; }
    if (a == 0x140004) { irqctrl_w(uint8_t(v)); return; }
    if (a == 0x140020) { adc_intr_ = false; adc_countdown_ = 1141; return; }
    if (a == 0x140030) { vibration_ = uint8_t(v); return; }
}

// MAME blitter_w
void WecLeMans::blit()
{
    const int minterm = blit_regs_[0] >> 8;
    int list_len = blit_regs_[0] & 0xff;
    uint32_t src = ((uint32_t(blit_regs_[2]) << 16) | blit_regs_[3]) & ~1u;
    uint32_t list = ((uint32_t(blit_regs_[4]) << 16) | blit_regs_[5]) & ~1u;
    uint32_t dest = ((uint32_t(blit_regs_[6]) << 16) | blit_regs_[7]) & ~1u;
    int size = blit_regs_[8] & 0xff;
    if (minterm != 2) {
        for (; size > 0; --size, src += 2, dest += 2) main_write16(dest & 0xffffff, main_read16(src & 0xffffff));
        return;
    }
    for (; list_len > 0; --list_len) {
        uint32_t i = src + main_read16((list + 2) & 0xffffff);
        const uint32_t j = i + uint32_t(size << 1);
        uint32_t d = dest;
        for (; i < j; d += 2, i += 2) main_write16(d & 0xffffff, main_read16(i & 0xffffff));
        main_write16((dest + 14) & 0xffffff, uint16_t(main_read16(list & 0xffffff) + 0x40)); // depth + colour (spr_color_offs)
        dest += 16;
        list += 4;
    }
    main_write16(dest & 0xffffff, 0xffff); // sprite list end marker
}

void WecLeMans::irqctrl_w(uint8_t v)
{
    // bit 0 SUBINT (IRQ 4 on 1->0), bit 1 /SUBRESET, bit 2 SOUND-ON (IRQ on
    // 1->0), bit 3 /SOUND-RESET, bits 4/5 scroll counters, bit 6 /TV-KILL
    if ((irqctrl_ & 1) && !(v & 1)) cpu_sub_->assert_irq(4);
    const bool sub_hold = !(v & 2);
    if (cpu_sub_->halted() && !sub_hold) cpu_sub_->reset();
    cpu_sub_->set_halted(sub_hold);
    if ((irqctrl_ & 4) && !(v & 4)) sound_.irq();
    sound_.set_reset_line(!(v & 8));
    irqctrl_ = v;
}

// ---------------------------------------------------------------------------

WecLeMans::WecLeMans()
{
    info_.id = "wecleman";
    info_.title = "WEC Le Mans 24";
    info_.year = "1986";
    info_.maker = "Konami";
    info_.native_width = SCREEN_W;
    info_.native_height = SCREEN_H;
    info_.refresh = FPS;
}

WecLeMans::~WecLeMans() = default;

bool WecLeMans::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    std::string e1, e2;
    bool v200 = false;
    if (!roms_.build(wec_regions(false), e1)) {
        if (!roms_.build(wec_regions(true), e2)) { err = e1; return false; }
        v200 = true;
    }
    info_.title = v200 ? "WEC Le Mans 24 (v2.00)" : "WEC Le Mans 24 (v2.01)";
    rom_a_ = roms_.region("maincpu");
    rom_b_ = roms_.region("sub");
    snd_rom_ = roms_.region("audiocpu");
    samples_ = roms_.region("k007232");

    // sprites (MAME init_wecleman): reverse the low 7 bits of each byte, swap
    // address lines, then unpack each nibble into a pixel (15 = transparent)
    spr_ = roms_.region("sprites");
    for (auto& b : spr_) {
        uint8_t r = b & 0x80;
        for (int k = 0; k < 7; ++k) if (b & (1 << k)) r |= uint8_t(1 << (6 - k));
        b = r;
    }
    {
        static const int bits[21] = {0, 1, 20, 19, 18, 17, 14, 9, 16, 6, 4, 7, 8, 15, 10, 11, 13, 5, 12, 3, 2};
        address_swap(spr_, bits);
        const size_t len = spr_.size();
        std::vector<uint8_t> un(len);
        for (size_t i = 0; i < len / 2; ++i) {
            uint8_t d = spr_[i];
            if ((d & 0xf0) == 0xf0) d &= 0x0f;
            if ((d & 0x0f) == 0x0f) d &= 0xf0;
            un[i * 2] = d >> 4;
            un[i * 2 + 1] = d & 0x0f;
        }
        spr_.swap(un);
    }
    std::vector<uint8_t> layers = roms_.region("layers");
    {
        static const int bits[21] = {20, 19, 18, 17, 16, 15, 12, 7, 14, 4, 2, 5, 6, 13, 8, 9, 11, 3, 10, 1, 0};
        address_swap(layers, bits);
    }
    std::vector<uint8_t> road = roms_.region("road");
    {
        static const int bits[21] = {20, 19, 18, 17, 16, 15, 14, 7, 12, 4, 2, 5, 6, 13, 8, 9, 11, 3, 10, 1, 0};
        address_swap(road, bits);
    }
    tiles_ = decode_gfx(layer_layout, layers.data(), layers.size());
    road_ = decode_gfx(road_layout(), road.data(), road.size());
    for (int row = 0; row < 256; ++row) {
        int a = -1, b = -1;
        for (int x = 0; x < 512; ++x)
            if (road_.tile(uint32_t((row << 3) + (x >> 6)))[x & 63] != 7) { if (a < 0) a = x; b = x; }
        strip_l_[row] = int16_t(a);
        strip_r_[row] = int16_t(b);
    }
    // MAME: patch out a stray pixel in the sky
    if (tiles_.count > 0xaca) tiles_.pixels[size_t(0xaca) * 64 + 7] = 0;
    VP_INFO("wecleman: %d tiles, %d road strips, %zu sprite pixels", tiles_.count, road_.count, spr_.size());

    bus_main_ = std::make_unique<BusMain>(*this);
    bus_sub_ = std::make_unique<BusSub>(*this);
    cpu_main_ = std::make_unique<M68000>(*bus_main_, "maincpu");
    cpu_sub_ = std::make_unique<M68000>(*bus_sub_, "sub");
    sound_.attach(&snd_rom_, &samples_);
    reset();
    return true;
}

void WecLeMans::reset()
{
    for (Mem16* m : {&ram_, &shared_, &page_, &txt_, &pal_, &spriteram_, &road_ram_}) m->clear();
    std::fill(std::begin(blit_regs_), std::end(blit_regs_), 0);
    std::fill(std::begin(prot_), std::end(prot_), 0);
    prot_state_ = false;
    irqctrl_ = 0;
    selected_ip_ = 0;
    vibration_ = 0;
    adc_result_ = 0;
    adc_intr_ = false;
    adc_countdown_ = -1;
    cloud_blend_ = BLEND_MAX;
    cloud_ds_ = 0;
    cloud_visible_ = false;
    sound_.reset();
    sound_.set_reset_line(true);
    cpu_main_->reset();
    cpu_sub_->reset();
    cpu_sub_->set_halted(true);
}

void WecLeMans::apply_inputs(const Inputs& in)
{
    uint8_t in0 = 0;                          // active high
    if (in.coin1) in0 |= 0x01;
    if (in.coin2) in0 |= 0x02;
    if (in.test) in0 |= 0x04;
    if (in.service) in0 |= 0x08;
    if (in.start1) in0 |= 0x10;
    if (in.gear_high) in0 |= 0x20;
    if (in.brake > 0.5f) in0 |= 0x40;
    in0_ = in0;
    in1_ = 0xf7;                              // motor / thermo switches idle
    dswa_ = 0xff;                             // 1 coin 1 credit
    dswb_ = 0xdf;                             // km/h, easy (MAME default), demo sounds on
    accel_ = uint8_t(std::lround(std::clamp(in.accel, 0.0f, 1.0f) * 128.0f));
    steer_ = uint8_t(std::clamp(0x80 + int(std::lround(std::clamp(in.steer, -1.0f, 1.0f) * 127.0f)), 0, 255));
}

void WecLeMans::run_frame(const Inputs& in)
{
    apply_inputs(in);
    const int per_line = CPU_CLOCK / FPS / LINES;           // 651
    const int z80_per_frame = konami::WecSound::CLOCK / FPS;
    int zdone = 0;
    for (int line = 0; line < LINES; ++line) {
        if (line == 232) cpu_main_->assert_irq(4);          // vblank
        else if ((line & 63) == 0) cpu_main_->assert_irq(5); // timer
        cpu_main_->run(per_line);
        if (!cpu_sub_->halted()) cpu_sub_->run(per_line);
        const int zt = int(int64_t(z80_per_frame) * (line + 1) / LINES);
        sound_.run(zt - zdone);
        zdone = zt;
        if (adc_countdown_ >= 0 && (adc_countdown_ -= per_line) < 0) {
            // conversion done: sample the selected input
            const int sel = (selected_ip_ >> 5) & 3;
            adc_result_ = sel == 0 ? accel_ : sel == 2 ? steer_ : 0;
            adc_intr_ = true;
        }
    }
    update_cloud();
    // the vibration output toggles on bumps and crashes
    vib_level_ = std::max(0.0f, vib_level_ - 1.0f / 12.0f);
    if (vibration_ != last_vib_) { ++vib_events_; last_vib_ = vibration_; vib_level_ = 1.0f; }
}

void WecLeMans::update_cloud()
{
    if (!cloud_visible_) return;
    cloud_blend_ += cloud_ds_;
    if (cloud_blend_ < 0) { cloud_blend_ = 0; cloud_ds_ = 0; ram_.w16(0x494, uint16_t(ram_.r16(0x494) | 1)); }
    else if (cloud_blend_ > BLEND_MAX) { cloud_blend_ = BLEND_MAX; cloud_ds_ = 0; cloud_visible_ = false; }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> WecLeMans::save_state() const
{
    StateWriter w;
    w.tag("PS86-WECLEMAN-1");
    w.blob(cpu_main_->save());
    w.blob(cpu_sub_->save());
    for (const Mem16* m : {&ram_, &shared_, &page_, &txt_, &pal_, &spriteram_, &road_ram_}) w.blob(m->b);
    w.bytes(blit_regs_, sizeof blit_regs_);
    w.bytes(prot_, sizeof prot_);
    w.put(prot_state_); w.put(irqctrl_); w.put(selected_ip_); w.put(vibration_);
    w.put(adc_result_); w.put(adc_intr_); w.put(adc_countdown_);
    w.put(cloud_blend_); w.put(cloud_ds_); w.put(cloud_visible_);
    w.blob(sound_.save());
    return w.data;
}

bool WecLeMans::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("PS86-WECLEMAN-1");
    if (!r.ok) return false;
    std::vector<uint8_t> a, b, snd;
    r.blob(a);
    r.blob(b);
    Mem16* dst[] = {&ram_, &shared_, &page_, &txt_, &pal_, &spriteram_, &road_ram_};
    std::vector<std::vector<uint8_t>> mems(7);
    for (auto& m : mems) r.blob(m);
    if (!r.ok) return false;
    for (int i = 0; i < 7; ++i) if (mems[size_t(i)].size() != dst[i]->b.size()) return false;
    r.bytes(blit_regs_, sizeof blit_regs_);
    r.bytes(prot_, sizeof prot_);
    r.get(prot_state_); r.get(irqctrl_); r.get(selected_ip_); r.get(vibration_);
    r.get(adc_result_); r.get(adc_intr_); r.get(adc_countdown_);
    r.get(cloud_blend_); r.get(cloud_ds_); r.get(cloud_visible_);
    r.blob(snd);
    if (!r.ok || !cpu_main_->load(a) || !cpu_sub_->load(b) || !sound_.load(snd)) return false;
    for (int i = 0; i < 7; ++i) dst[i]->b = mems[size_t(i)];
    return true;
}

// ---------------------------------------------------------------------------
// Sprites (MAME get_sprite_info / sortsprite)
// ---------------------------------------------------------------------------
void WecLeMans::list_sprites(std::vector<Sprite>& out) const
{
    out.clear();
    for (int n = 0; n < 256; ++n) {
        const size_t o = size_t(n) * 8;
        const uint16_t w0 = spriteram_.w(o);
        if (w0 == 0xffff) break;
        Sprite s{};
        s.y = w0 & 0xff;
        int total_h = (w0 >> 8) - s.y;
        if (total_h < 1) continue;
        const uint16_t w1 = spriteram_.w(o + 1), w2 = spriteram_.w(o + 2), w3 = spriteram_.w(o + 3), w4 = spriteram_.w(o + 4);
        const uint16_t w7 = spriteram_.w(o + 7);
        s.x = w1 & 0x1ff;
        const int bank = w1 >> 10;
        if (bank == 0x3f) continue;
        int tile_w = w2 & 0xff;
        if (tile_w < 1) continue;
        s.shadow = (w2 & 0x4000) != 0;
        const int code = w3, zoom = w4;
        s.pal = (w7 & 0xff) << 4;
        // 16 banks of 0x8000 x 8 pixels, mirrored
        int64_t gfx = (int64_t((bank >> 1) & 15) << 15) + (code & 0x7fff);
        s.flipx = (code & 0x8000) != 0;
        if (s.flipx) gfx += 1 - tile_w;
        s.flipy = (w1 & 0x0200) != 0;
        gfx <<= 3;
        tile_w <<= 3;
        const int tile_h = (total_h * 0x80) / (0x80 - (zoom >> 8));
        if (gfx < 0 || gfx + int64_t(tile_w) * tile_h - 1 >= int64_t(spr_.size())) continue;
        s.gfx = uint32_t(gfx);
        s.tile_w = tile_w;
        s.tile_h = tile_h;
        s.total_w = tile_w - (tile_w * (zoom & 0xff)) / 0x80;
        s.total_h = total_h + 1;
        s.x += SPR_OFFS_X;
        s.y += SPR_OFFS_Y;
        s.key = w7 >> 8;
        s.index = int(out.size());
        if (s.total_w < 1) continue;
        out.push_back(s);
    }
    // ascending key; equal keys: the later entry first (MAME sortsprite)
    std::stable_sort(out.begin(), out.end(), [](const Sprite& a, const Sprite& b) {
        if (a.key != b.key) return a.key < b.key;
        return a.index > b.index;
    });
}

void WecLeMans::dump_sprites(FILE* f) const
{
    std::vector<Sprite> v;
    list_sprites(v);
    for (const auto& s : v) {
        const int bottom = std::clamp(s.y + s.total_h - 1, 0, SCREEN_H - 1);
        const uint16_t r = road_ram_.w(size_t(bottom));
        std::fprintf(f, "  ground inv %.3f key inv %.3f  ", (r >> 8) == 4 ? double(road_row_inv(r & 0xff)) : 0.0, double(s.key + 2) / 215.0);
        std::fprintf(f, "  spr %3d key %02x x %4d y %4d w %3d h %3d tile %3dx%3d pal %03x %s%s%s\n", s.index, s.key, s.x, s.y, s.total_w,
                     s.total_h, s.tile_w, s.tile_h, s.pal, s.flipx ? "fx " : "", s.flipy ? "fy " : "", s.shadow ? "shadow" : "");
    }
}

void WecLeMans::dump_road(FILE* f) const
{
    if (std::getenv("VP_WEC_STRIPS")) {
        for (int row = 0; row < 256; row += 8) {
            int a = -1, b = -1, hist[8] = {};
            for (int x = 0; x < 512; ++x) {
                const int p = road_.tile(uint32_t((row << 3) + (x >> 6)))[x & 63];
                hist[p & 7]++;
                if (p != 7) { if (a < 0) a = x; b = x; }
            }
            std::fprintf(f, "strip %3d: %3d..%3d w %3d  hist %d %d %d %d %d %d %d %d\n", row, a, b, b - a, hist[0], hist[1], hist[2], hist[3], hist[4],
                         hist[5], hist[6], hist[7]);
        }
    }
    std::fprintf(f, "irqctrl %02x vib %02x events %d  cloud %d/%d\n", irqctrl_, vibration_, vib_events_, cloud_visible_, cloud_blend_);
    for (int y = 0; y < SCREEN_H; y += 4) {
        const uint16_t r = road_ram_.w(size_t(y));
        std::fprintf(f, "  line %3d  road %04x scroll %04x col %04x  inv %.3f\n", y, r, road_ram_.w(size_t(y) + 256),
                     road_ram_.w(size_t(y) + 512), line_inv_[y]);
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
float WecLeMans::road_row_inv(int row) const
{
    // The road graphics hold one pre-drawn perspective strip per row: the
    // road is 2.25 * (row - 28) pixels wide, so 1/z grows linearly with
    // (row - 28). The player's car sits on row ~238 (screen line ~214).
    return std::max(0.002f, (float(row) - 28.0f) / 210.0f);
}

void WecLeMans::begin_render(const stereo::Settings&)
{
    // palette: 12-bit RGB, red in the low nibble (+ MAME's colour hacks)
    for (int i = 0; i < 2048; ++i) {
        const uint16_t v = pal_.w(size_t(i));
        const uint32_t r = (v & 15) * 17, g = ((v >> 4) & 15) * 17, b = ((v >> 8) & 15) * 17;
        rgb_[size_t(i)] = 0xff000000u | (b << 16) | (g << 8) | r;
    }
    rgb_[0x27] = rgb_[0x24];
    if (cloud_visible_) rgb_[0] = rgb_[0x40] = rgb_[0x200] = rgb_[0x205];

    road_active_ = false;
    for (int y = 0; y < SCREEN_H; ++y) {
        const uint16_t r = road_ram_.w(size_t(y));
        line_inv_[y] = (r >> 8) == 0x04 ? road_row_inv(r & 0xff) : 0.0f;
        road_active_ = road_active_ || line_inv_[y] > 0.0f;
    }
    if (!(irqctrl_ & 0x40)) road_active_ = false;
    list_sprites(frame_sprites_);
    fb_ = Feedback{};
    if (road_active_)
        road_feel(SCREEN_H, SCREEN_W * 0.5f, float(SCREEN_W),
                  [&](int y, float& l, float& r) {
                      const int row = road_ram_.w(size_t(y)) & 0xff;
                      if (strip_l_[row] < 0) return false;
                      const int scroll = int(road_ram_.w(size_t(y) + 256)) + (0x18 - 0xe00);
                      l = std::max(0.0f, float(strip_l_[row] - scroll));
                      r = std::min(float(SCREEN_W - 1), float(strip_r_[row] - scroll));
                      return r > l;
                  },
                  [&](int y) { return line_inv_[y]; }, fb_);
}

std::string WecLeMans::stereo_debug() const
{
    char b[80];
    std::snprintf(b, sizeof b, "road active=%d", road_active_ ? 1 : 0);
    return b;
}

Feedback WecLeMans::feedback() const
{
    Feedback f = fb_;
    const uint16_t v = ram_.r16(0x424); // speed (BCD), MAME driver notes
    f.speed_kmh = float(((v >> 12) & 15) * 1000 + ((v >> 8) & 15) * 100 + ((v >> 4) & 15) * 10 + (v & 15)) / 10.0f; // BCD, tenths
    f.top_kmh = 400.0f;
    f.rumble = vib_level_;
    return f;
}

void WecLeMans::render(const RenderOptions& opt, Image& out)
{
    const int s = std::clamp(opt.scale, 1, 16);
    const int W = SCREEN_W * s, H = SCREEN_H * s;
    out.resize(W, H);
    uint32_t* px = out.px.data();
    std::fill(out.px.begin(), out.px.end(), 0xff000000u);
    const stereo::Eye e = road_active_ ? opt.eye : stereo::Eye{};
    const bool video_on = (irqctrl_ & 0x40) != 0;
    if (!video_on) return;
    auto shift_of = [&](float inv) { return e.shift_px(inv, s); };
    const int sh_far = shift_of(stereo::INV_FAR), sh_near = shift_of(stereo::INV_NEAR_BG), sh_hud = shift_of(e.inv_hud);

    // ---- sky lines (road RAM lines marked 0x02)
    for (int y = 0; y < SCREEN_H; ++y) {
        const uint16_t r = road_ram_.w(size_t(y));
        if ((r >> 8) != 0x02) continue;
        const uint32_t c = rgb_[size_t(0x7f0 + (road_ram_.w(size_t(y) + 512) & 0xf))];
        for (int yy = y * s; yy < (y + 1) * s; ++yy) std::fill(px + size_t(yy) * W, px + size_t(yy + 1) * W, c);
    }

    // ---- tile layers: 128x64 tiles (4 pages of 64x32) with line scroll
    auto tile_pixel = [&](uint16_t code, int tx, int ty, uint32_t& col) -> bool {
        const int pix = tiles_.tile(code & 0xfff)[ty * 8 + tx];
        if (!pix) return false;
        const int color = ((code >> 5) & 0x78) + (code >> 12);
        col = rgb_[size_t((color * 8 + pix) & 0x7ff)];
        return true;
    };
    auto draw_scroll_layer = [&](bool fg, int shift) {
        const uint16_t sel = txt_.w(fg ? 0xefc / 2 : 0xefe / 2);
        const int pages[4] = {(sel >> 4) & 3, sel & 3, (sel >> 12) & 3, (sel >> 8) & 3};
        const int yscroll = txt_.w(fg ? 0xf24 / 2 : 0xf26 / 2) & 511;
        for (int y = 0; y < SCREEN_H; ++y) {
            const int sy = (y + yscroll) & 511;
            const int xscroll = txt_.w(size_t((fg ? 0xf80 : 0xf82) / 2 + 2 * (y >> 3))) + 0xb0;
            const int row = sy >> 3, ty = sy & 7;
            for (int X = 0; X < W; ++X) {
                const int sx = (floor_div(X - shift, s) + xscroll) & 1023;
                const int col = sx >> 3;
                const int page = pages[(col >> 6) + ((row >> 5) << 1)];
                uint16_t code = page_.w(size_t((col & 0x3f) + ((row & 0x1f) << 6) + (page << 11)));
                if (fg && (!code || code == 0xffff)) code = 0x20;
                uint32_t c;
                if (tile_pixel(code, sx & 7, ty, c))
                    for (int yy = y * s; yy < (y + 1) * s; ++yy) px[size_t(yy) * W + X] = c;
            }
        }
    };
    draw_scroll_layer(false, sh_far);

    // ---- cloud transition (MAME draw_cloud): page 3 blended over the sky
    if (cloud_visible_) {
        const int alpha = cloud_blend_ / BLEND_STEPS;
        if (alpha <= 0x1f) {
            const int sx0 = txt_.w(0xfee / 2) + 0xb0, sy0 = txt_.w(0xf26 / 2) & 511;
            for (int y = 0; y < SCREEN_H; ++y) {
                const int ty = (y + sy0) & 255;
                for (int X = 0; X < W; ++X) {
                    const int tx = (floor_div(X - sh_far, s) + sx0) & 511;
                    const uint16_t code = page_.w(0x1800 + size_t((ty >> 3) * 64 + (tx >> 3)));
                    const int pix = tiles_.tile(code & 0xfff)[(ty & 7) * 8 + (tx & 7)];
                    const int color = ((code >> 5) & 0x78) + (code >> 12);
                    const uint32_t src = rgb_[size_t((color * 8 + pix) & 0x7ff)];
                    for (int yy = y * s; yy < (y + 1) * s; ++yy) {
                        uint32_t& d = px[size_t(yy) * W + X];
                        if (alpha == 0) { d = src; continue; }
                        auto ch = [&](int sh) {
                            const int sc = int((src >> sh) & 0xff) >> 3, dc = int((d >> sh) & 0xff) >> 3;
                            const int v = std::clamp((((dc - sc) * alpha) >> 5) + dc, 0, 31);
                            return uint32_t((v << 3) | (v >> 2)) << sh;
                        };
                        d = 0xff000000u | ch(0) | ch(8) | ch(16);
                    }
                }
            }
        }
    }
    draw_scroll_layer(true, sh_near);

    // ---- road lines (marked 0x04): one 512-pixel graphics row per line,
    //      with raised kerbs drawn a few lines higher
    static const int road_color[48] = {
        0x3f1, 0x3f3, 0x3f5, 0x3fd, 0x3fd, 0x3fb, 0x3fd, 0x7ff, 0x3f0, 0x3f2, 0x3f4, 0x3fc, 0x3fc, 0x3fb, 0x3fc, 0x7fe,
        0, 0, 0, 0x3f9, 0x3f9, 0, 0, 0, 0, 0, 0, 0x3f8, 0x3f8, 0, 0, 0,
        0, 0, 0, 0x3f7, 0, 0, 0, 0, 0, 0, 0, 0x3f6, 0, 0, 0, 0};
    for (int y = 0; y < SCREEN_H; ++y) {
        const uint16_t r = road_ram_.w(size_t(y));
        if ((r >> 8) != 0x04) continue;
        const int row = r & 0xff;
        const uint8_t* strip0 = road_.tile(uint32_t(row) << 3);
        const int mdy = (row * 5) >> 8, tdy = (row * 7) >> 8;
        const int scroll = int(road_ram_.w(size_t(y) + 256)) + (0x18 - 0xe00);
        const int set = (road_ram_.w(size_t(y) + 512) << 3) & 8;
        const int shift = shift_of(line_inv_[y]);
        for (int X = 0; X < W; ++X) {
            const int sx = floor_div(X - shift, s) + scroll;
            int body, mid = 0, top = 0;
            if (sx >= 0 && sx < 512) {
                const int pix = road_.tile(uint32_t((row << 3) + (sx >> 6)))[sx & 63];
                (void)strip0;
                body = road_color[set + pix];
                mid = road_color[set + pix + 16];
                top = road_color[set + pix + 32];
            } else {
                body = road_color[set + 7];
            }
            for (int yy = y * s; yy < (y + 1) * s; ++yy) {
                px[size_t(yy) * W + X] = rgb_[size_t(body)];
                if (mid && yy - mdy * s >= 0) px[size_t(yy - mdy * s) * W + X] = rgb_[size_t(mid)];
                if (top && yy - tdy * s >= 0) px[size_t(yy - tdy * s) * W + X] = rgb_[size_t(top)];
            }
        }
    }

    // ---- sprites, back to front (MAME do_blit_zoom32)
    const bool depth = !e.mono() && road_active_;
    for (const Sprite& sp : frame_sprites_) {
        // depth: the sprite's sort key is its nearness (inv ~ (key + 2) /
        // 215 against the road). Where the sprite stands on the road and
        // agrees with the key, the road line is the finer measure; things
        // in the air (gantries, banners) go by the key alone.
        const int bottom = std::clamp(sp.y + sp.total_h - 1, 0, SCREEN_H - 1);
        const float inv_key = float(sp.key + 2) / 215.0f;
        const float ground = line_inv_[bottom];
        const float inv = (ground > 0.0f && std::fabs(ground / inv_key - 1.0f) < 0.3f) ? ground : inv_key;
        const int shift = depth ? shift_of(inv) : 0;
        const int x0 = sp.flipx ? sp.x + 1 : sp.x - 1; // MAME's one-pixel nudge
        const int64_t fdx = (int64_t(sp.tile_w) << 20) / sp.total_w;
        const int64_t fdy = (int64_t(sp.tile_h) << 20) / sp.total_h;
        const uint32_t* pal = rgb_.data() + (sp.pal & 0x7f0);
        const int yA = sp.y, yB = sp.y + sp.total_h;
        for (int Y = std::max(0, yA * s); Y < std::min(H, yB * s); ++Y) {
            // output row -> source row (sub-pixel)
            const int64_t ry = (int64_t(Y) - int64_t(yA) * s);
            int srow = int(((ry * fdy) / s + (1 << 19)) >> 20);
            if (sp.flipy) srow = int(((int64_t(yB) * s - 1 - Y) * fdy / s + (1 << 19)) >> 20);
            if (srow < 0 || srow >= sp.tile_h) continue;
            const uint8_t* src = spr_.data() + sp.gfx + size_t(srow) * size_t(sp.tile_w);
            uint32_t* dst = px + size_t(Y) * W;
            const int XA = x0 * s + shift, XB = (x0 + sp.total_w) * s + shift;
            for (int X = std::max(0, XA); X < std::min(W, XB); ++X) {
                int64_t rx = int64_t(X - XA);
                if (sp.flipx) rx = int64_t(XB - 1 - X);
                const int sc = int((rx * fdx / s) >> 20);
                if (sc >= sp.tile_w) continue;
                const int p = src[sc];
                if (!p) continue;
                if (sp.shadow && p == 0xa) dst[X] = 0xff000000u | ((dst[X] >> 1) & 0x7f7f7f);
                else dst[X] = pal[p];
            }
        }
    }

    // ---- text layer (64x32, fixed)
    for (int y = 0; y < SCREEN_H; ++y) {
        const int sy = y & 255;
        for (int X = 0; X < W; ++X) {
            const int sx = (floor_div(X - sh_hud, s) + 176) & 511;
            const uint16_t code = txt_.w(size_t((sy >> 3) * 64 + (sx >> 3)));
            uint32_t c;
            if (tile_pixel(code, sx & 7, sy & 7, c))
                for (int yy = y * s; yy < (y + 1) * s; ++yy) px[size_t(yy) * W + X] = c;
        }
    }
}

} // namespace vp
