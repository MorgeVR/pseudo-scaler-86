#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/hotchase.h"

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

// MAME 'hotchase' (set 1)
static std::vector<RegionSpec> hc_regions()
{
    return {
        {"maincpu", 0x40000, {
            {"763k05", 0xf34fef0b, 0x10000, 0x00000, L::Even16}, {"763k04", 0x60f73178, 0x10000, 0x00001, L::Even16},
            {"763k03", 0x28e3a444, 0x10000, 0x20000, L::Even16}, {"763k02", 0x9510f961, 0x10000, 0x20001, L::Even16}}},
        {"sub", 0x20000, {{"763k07", 0xae12fa90, 0x10000, 0x00000, L::Even16}, {"763k06", 0xb77e0c07, 0x10000, 0x00001, L::Even16}}},
        {"audiocpu", 0x8000, {{"763f01", 0x4fddd061, 0x8000, 0, L::Bytes}}},
        {"sprites", 0x600000, {
            {"763e17", 0x8db4e0aa, 0x80000, 0x000000, L::WordSwap16}, {"763e20", 0xa22c6fce, 0x80000, 0x080000, L::WordSwap16},
            {"763e18", 0x50920d01, 0x80000, 0x100000, L::WordSwap16}, {"763e21", 0x77e0e93e, 0x80000, 0x180000, L::WordSwap16},
            {"763e19", 0xa2622e56, 0x80000, 0x200000, L::WordSwap16}, {"763e22", 0x967c49d1, 0x80000, 0x280000, L::WordSwap16}}},
        {"k051316_1", 0x20000, {{"763e14", 0x60392aa1, 0x20000, 0}}},
        // first half of the ROM is empty: MAME loads the second half
        {"k051316_2", 0x10000, {{"763a13", 0x8bed8e0d, 0x10000, 0}}},
        {"road", 0x20000, {{"763e15", 0x7110aa43, 0x20000, 0}}},
        {"k007232_1", 0x40000, {{"763e11", 0x9d99a5a7, 0x40000, 0}}},
        {"k007232_2", 0x40000, {{"763e10", 0xca409210, 0x40000, 0}}},
        {"k007232_3", 0x100000, {{"763e08", 0x054a9a63, 0x80000, 0x00000}, {"763e09", 0xc39857db, 0x80000, 0x80000}}},
    };
}

static constexpr int SCREEN_W = 320, SCREEN_H = 224;
static constexpr int CPU_CLOCK = 10000000, FPS = 60, LINES = 256;
static constexpr int SPR_OFFS_X = -0xc0, SPR_OFFS_Y = 0;

// ---------------------------------------------------------------------------
// Buses
// ---------------------------------------------------------------------------
struct HotChase::BusMain : Bus {
    HotChase& m;
    explicit BusMain(HotChase& g) : m(g) {}
    uint16_t read16(uint32_t a) override { return m.main_read16(a & 0xfffffe); }
    uint8_t read8(uint32_t a) override
    {
        a &= 0xffffff;
        if (a == 0x140021) { m.adc_intr_ = false; return m.adc_result_; }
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
    void write8(uint32_t a, uint8_t v) override { m.main_write8(a & 0xffffff, v); }
};

struct HotChase::BusSub : Bus {
    HotChase& m;
    explicit BusSub(HotChase& g) : m(g) {}
    Mem16* mem(uint32_t a, uint32_t& off)
    {
        if (a >= 0x020000 && a < 0x021000) { off = a - 0x020000; return &m.road_ram_; }
        if (a >= 0x040000 && a < 0x044000) { off = a - 0x040000; return &m.shared_; }
        if (a >= 0x060000 && a < 0x061000) { off = a - 0x060000; return &m.sub_ram_; }
        if (a >= 0x061000 && a < 0x061020) { off = a - 0x061000; return &m.sub_regs_; }
        return nullptr;
    }
    uint16_t read16(uint32_t a) override
    {
        a &= 0xfffffe;
        if (a < m.rom_b_.size()) return uint16_t((m.rom_b_[a] << 8) | m.rom_b_[a + 1]);
        uint32_t o;
        if (Mem16* mm = mem(a, o)) return mm->r16(o);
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
        uint32_t o;
        if (Mem16* mm = mem(a & 0xfffffe, o)) mm->w16(o, v);
    }
    void write8(uint32_t a, uint8_t v) override
    {
        uint32_t o;
        if (Mem16* mm = mem(a & 0xffffff, o)) mm->w8(o, v);
    }
};

uint16_t HotChase::main_read16(uint32_t a)
{
    if (a < rom_a_.size()) return uint16_t((rom_a_[a] << 8) | rom_a_[a + 1]);
    if (a >= 0x040000 && a < 0x042000) return ram_a_.r16(a - 0x040000);
    if (a >= 0x060000 && a < 0x064000) return ram_b_.r16(a - 0x060000);
    if (a >= 0x120000 && a < 0x124000) return shared_.r16(a - 0x120000);
    if (a >= 0x130000 && a < 0x131000) return spriteram_.r16(a - 0x130000);
    if (a >= 0x110000 && a < 0x112000) return pal_.r16(a - 0x110000);
    if (a >= 0x100000 && a < 0x101000) return bg_.read(int((a - 0x100000) >> 1));
    if (a >= 0x102000 && a < 0x103000) return fg_.read(int((a - 0x102000) >> 1));
    if (a >= 0x080000 && a < 0x080012) return blit_regs_[(a - 0x080000) >> 1];
    if (a == 0x140010) return in0_;
    if (a == 0x140012) {
        uint8_t v = uint8_t(in1_ & ~0x18);
        if (!adc_intr_) v |= 0x08;          // ADC0804 INTR (low when a result is ready)
        if (sound_.handshake()) v |= 0x10;  // sound CPU acknowledge
        return v;
    }
    if (a == 0x140014) return dsw2_;
    if (a == 0x140016) return dsw1_;
    if (a == 0x140020) { adc_intr_ = false; return adc_result_; }
    return 0;
}

void HotChase::palette_w(int i, uint16_t v)
{
    // xBGR + 4-4-4: the top bits extend each channel to 5 bits
    const int r = ((v << 1) & 0x1e) | ((v >> 12) & 1);
    const int g = ((v >> 3) & 0x1e) | ((v >> 13) & 1);
    const int b = ((v >> 7) & 0x1e) | ((v >> 14) & 1);
    auto p5 = [](int x) { return uint32_t((x << 3) | (x >> 2)); };
    pens_[size_t(i)] = 0xff000000u | (p5(b) << 16) | (p5(g) << 8) | p5(r);
    pens_[size_t(i) + 0x800] = 0xff000000u | ((p5(b >> 1) / 2) << 16) | ((p5(g >> 1) / 2) << 8) | (p5(r >> 1) / 2);
}

void HotChase::main_write16(uint32_t a, uint16_t v)
{
    if (a >= 0x040000 && a < 0x042000) { ram_a_.w16(a - 0x040000, v); return; }
    if (a >= 0x060000 && a < 0x064000) { ram_b_.w16(a - 0x060000, v); return; }
    if (a >= 0x120000 && a < 0x124000) { shared_.w16(a - 0x120000, v); return; }
    if (a >= 0x130000 && a < 0x131000) { spriteram_.w16(a - 0x130000, v); return; }
    if (a >= 0x110000 && a < 0x112000) { pal_.w16(a - 0x110000, v); palette_w(int((a - 0x110000) >> 1), v); return; }
    if (a >= 0x100000 && a < 0x101000) { bg_.write(int((a - 0x100000) >> 1), uint8_t(v)); return; }
    if (a >= 0x101000 && a < 0x101020) { bg_.ctrl_w(int((a - 0x101000) >> 1), uint8_t(v)); return; }
    if (a >= 0x102000 && a < 0x103000) { fg_.write(int((a - 0x102000) >> 1), uint8_t(v)); return; }
    if (a >= 0x103000 && a < 0x103020) { fg_.ctrl_w(int((a - 0x103000) >> 1), uint8_t(v)); return; }
    if (a >= 0x080000 && a < 0x080012) {
        blit_regs_[(a - 0x080000) >> 1] = v;
        if (a == 0x080010) blit();
        return;
    }
    if (a == 0x140000) { sound_.latch_w(uint8_t(v)); return; }
    if (a == 0x140002) { selected_ip_ = uint8_t(v); return; }
    if (a == 0x140004) { irqctrl_w(uint8_t(v)); return; }
    if (a == 0x140020) { adc_intr_ = false; adc_countdown_ = 1141; return; }
    if (a == 0x140030) { vibration_ = uint8_t(v); return; }
}

void HotChase::main_write8(uint32_t a, uint8_t v)
{
    auto mem = [&](Mem16& mm, uint32_t base) { mm.w8(a - base, v); };
    if (a >= 0x040000 && a < 0x042000) { mem(ram_a_, 0x040000); return; }
    if (a >= 0x060000 && a < 0x064000) { mem(ram_b_, 0x060000); return; }
    if (a >= 0x120000 && a < 0x124000) { mem(shared_, 0x120000); return; }
    if (a >= 0x130000 && a < 0x131000) { mem(spriteram_, 0x130000); return; }
    if (a >= 0x110000 && a < 0x112000) {
        mem(pal_, 0x110000);
        const uint32_t w = (a - 0x110000) & ~1u;
        palette_w(int(w >> 1), pal_.r16(w));
        return;
    }
    if (a >= 0x100000 && a < 0x101000) { if (a & 1) bg_.write(int((a - 0x100000) >> 1), v); return; }
    if (a >= 0x101000 && a < 0x101020) { if (a & 1) bg_.ctrl_w(int((a - 0x101000) >> 1), v); return; }
    if (a >= 0x102000 && a < 0x103000) { if (a & 1) fg_.write(int((a - 0x102000) >> 1), v); return; }
    if (a >= 0x103000 && a < 0x103020) { if (a & 1) fg_.ctrl_w(int((a - 0x103000) >> 1), v); return; }
    if (a >= 0x080000 && a < 0x080012) {
        uint16_t& r = blit_regs_[(a - 0x080000) >> 1];
        r = (a & 1) ? uint16_t((r & 0xff00) | v) : uint16_t((r & 0x00ff) | (v << 8));
        if (a == 0x080010) blit();
        return;
    }
    if (a == 0x140001) { sound_.latch_w(v); return; }
    if (a == 0x140003) { selected_ip_ = v; return; }
    if (a == 0x140005) { irqctrl_w(v); return; }
    if (a == 0x140021) { adc_intr_ = false; adc_countdown_ = 1141; return; }
    if (a == 0x140031) { vibration_ = v; return; }
}

// MAME blitter_w (Hot Chase: no colour offset)
void HotChase::blit()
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
        main_write16((dest + 14) & 0xffffff, main_read16(list & 0xffffff));
        dest += 16;
        list += 4;
    }
    main_write16(dest & 0xffffff, 0xffff);
}

void HotChase::irqctrl_w(uint8_t v)
{
    if ((irqctrl_ & 1) && !(v & 1)) cpu_sub_->assert_irq(4);
    const bool sub_hold = !(v & 2);
    if (cpu_sub_->halted() && !sub_hold) cpu_sub_->reset();
    cpu_sub_->set_halted(sub_hold);
    if ((irqctrl_ & 4) && !(v & 4)) sound_.irq();
    sound_.set_reset_line(!(v & 8));
    irqctrl_ = v;
}

// ---------------------------------------------------------------------------

HotChase::HotChase()
{
    info_.id = "hotchase";
    info_.title = "Hot Chase";
    info_.year = "1988";
    info_.maker = "Konami";
    info_.native_width = SCREEN_W;
    info_.native_height = SCREEN_H;
    info_.refresh = FPS;
}

HotChase::~HotChase() = default;

int HotChase::road_pixel(int row, int p) const
{
    // 16 tiles of 64 doubled pixels (32 nibbles, high nibble first) per line
    const size_t tile = size_t(row & 0x1ff) * 16 + size_t((p >> 6) & 15);
    const int k = (p & 63) >> 1;
    const uint8_t b = road_[(tile * 16 + size_t(k >> 1)) % road_.size()];
    return (k & 1) ? (b & 15) : (b >> 4);
}

bool HotChase::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    if (!roms_.build(hc_regions(), err)) return false;
    rom_a_ = roms_.region("maincpu");
    rom_b_ = roms_.region("sub");
    snd_rom_ = roms_.region("audiocpu");
    smp1_ = roms_.region("k007232_1");
    smp2_ = roms_.region("k007232_2");
    smp3_ = roms_.region("k007232_3");
    road_ = roms_.region("road");
    bg_.set_gfx(roms_.region("k051316_1"));
    {
        std::vector<uint8_t> f = roms_.region("k051316_2");
        fg_.set_gfx(std::vector<uint8_t>(f.begin() + 0x8000, f.end()));
    }
    bg_.set_offsets(8, -16);
    bg_.set_wrap(true);
    fg_.set_offsets(8, -16);
    fg_.set_wrap(false);

    // sprites (MAME hotchase_sprite_decode): per 1 MB bank, 2 bytes from the
    // first half then 2 from the second, each nibble a pixel (15 -> 0)
    {
        const std::vector<uint8_t> src = roms_.region("sprites");
        const size_t bank = 0x100000;
        spr_.assign(src.size() * 2, 0);
        auto put = [](uint8_t d, uint8_t*& o) {
            if ((d & 0xf0) == 0xf0) d &= 0x0f;
            if ((d & 0x0f) == 0x0f) d &= 0xf0;
            *o++ = d >> 4;
            *o++ = d & 0x0f;
        };
        for (size_t bi = 0; bi < src.size() / bank; ++bi) {
            const uint8_t* p1 = src.data() + bi * bank;
            const uint8_t* p2 = p1 + bank / 2;
            uint8_t* o = spr_.data() + bi * bank * 2;
            uint8_t* const end = o + bank * 2;
            while (o < end) {
                put(*p1++, o); put(*p1++, o);
                put(*p2++, o); put(*p2++, o);
            }
        }
    }
    for (int row = 0; row < 512; ++row) {
        int a = -1, b = -1;
        for (int p = 0; p < 1024; ++p)
            if (road_pixel(row, p)) { if (a < 0) a = p; b = p; }
        strip_l_[row] = int16_t(a);
        strip_r_[row] = int16_t(b);
        a = b = -1;
        for (int p = 0; p < 1024; ++p) {
            const int v = road_pixel(row, p);
            if (v && v != 0xa && v != 0xb) { if (a < 0) a = p; b = p; }
        }
        surf_l_[row] = int16_t(a);
        surf_r_[row] = int16_t(b);
    }

    bus_main_ = std::make_unique<BusMain>(*this);
    bus_sub_ = std::make_unique<BusSub>(*this);
    cpu_main_ = std::make_unique<M68000>(*bus_main_, "maincpu");
    cpu_sub_ = std::make_unique<M68000>(*bus_sub_, "sub");
    sound_.attach(&snd_rom_, &smp1_, &smp2_, &smp3_);
    reset();
    return true;
}

void HotChase::reset()
{
    for (Mem16* m : {&ram_a_, &ram_b_, &shared_, &spriteram_, &road_ram_, &sub_ram_, &sub_regs_}) m->clear();
    // MAME: palette RAM starts white
    for (int i = 0; i < 0x1000; ++i) { pal_.set_w(size_t(i), 0xffff); palette_w(i, 0xffff); }
    bg_.reset();
    fg_.reset();
    std::fill(std::begin(blit_regs_), std::end(blit_regs_), 0);
    irqctrl_ = 0;
    selected_ip_ = 0;
    vibration_ = last_vib_ = 0;
    vib_level_ = 0.0f;
    adc_result_ = 0;
    adc_intr_ = false;
    adc_countdown_ = -1;
    sound_.reset();
    sound_.set_reset_line(true);
    cpu_main_->reset();
    cpu_sub_->reset();
    cpu_sub_->set_halted(true);
}

void HotChase::apply_inputs(const Inputs& in)
{
    uint8_t in0 = 0xff;                       // active low
    if (in.coin1) in0 &= ~0x01;
    if (in.coin2) in0 &= ~0x02;
    if (in.test) in0 &= ~0x04;
    if (in.service) in0 &= ~0x08;
    if (in.start1) in0 &= ~0x10;
    if (in.gear_high) in0 &= ~0x20;
    if (in.brake > 0.5f) in0 &= ~0x40;
    in0_ = in0;
    in1_ = 0xff;
    accel_ = uint8_t(std::lround(std::clamp(in.accel, 0.0f, 1.0f) * 128.0f));
    steer_ = uint8_t(std::clamp(0x80 + int(std::lround(std::clamp(in.steer, -1.0f, 1.0f) * 127.0f)), 0, 255));
}

void HotChase::run_frame(const Inputs& in)
{
    apply_inputs(in);
    const int per_line = CPU_CLOCK / FPS / LINES;
    const int snd_per_frame = konami::HotChaseSound::CPU_CLOCK / FPS;
    int sdone = 0;
    for (int line = 0; line < LINES; ++line) {
        if (line == 224) cpu_main_->assert_irq(4); // vblank
        cpu_main_->run(per_line);
        if (!cpu_sub_->halted()) cpu_sub_->run(per_line);
        const int st = int(int64_t(snd_per_frame) * (line + 1) / LINES);
        sound_.run(st - sdone);
        sdone = st;
        if (adc_countdown_ >= 0 && (adc_countdown_ -= per_line) < 0) {
            const int sel = (selected_ip_ >> 5) & 3;
            adc_result_ = sel == 0 ? accel_ : sel == 2 ? steer_ : 0;
            adc_intr_ = true;
        }
    }
    vib_level_ = std::max(0.0f, vib_level_ - 1.0f / 12.0f);
    if (vibration_ != last_vib_) { last_vib_ = vibration_; vib_level_ = 1.0f; }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> HotChase::save_state() const
{
    StateWriter w;
    w.tag("PS86-HOTCHASE-1");
    w.blob(cpu_main_->save());
    w.blob(cpu_sub_->save());
    for (const Mem16* m : {&ram_a_, &ram_b_, &shared_, &pal_, &spriteram_, &road_ram_, &sub_ram_, &sub_regs_}) w.blob(m->b);
    bg_.save(w);
    fg_.save(w);
    w.bytes(blit_regs_, sizeof blit_regs_);
    w.put(irqctrl_); w.put(selected_ip_); w.put(vibration_);
    w.put(adc_result_); w.put(adc_intr_); w.put(adc_countdown_);
    w.blob(sound_.save());
    return w.data;
}

bool HotChase::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("PS86-HOTCHASE-1");
    if (!r.ok) return false;
    std::vector<uint8_t> a, b, snd;
    r.blob(a);
    r.blob(b);
    Mem16* dst[] = {&ram_a_, &ram_b_, &shared_, &pal_, &spriteram_, &road_ram_, &sub_ram_, &sub_regs_};
    std::vector<std::vector<uint8_t>> mems(8);
    for (auto& m : mems) r.blob(m);
    if (!r.ok) return false;
    for (int i = 0; i < 8; ++i) if (mems[size_t(i)].size() != dst[i]->b.size()) return false;
    bg_.load(r);
    fg_.load(r);
    r.bytes(blit_regs_, sizeof blit_regs_);
    r.get(irqctrl_); r.get(selected_ip_); r.get(vibration_);
    r.get(adc_result_); r.get(adc_intr_); r.get(adc_countdown_);
    r.blob(snd);
    if (!r.ok || !cpu_main_->load(a) || !cpu_sub_->load(b) || !sound_.load(snd)) return false;
    for (int i = 0; i < 8; ++i) dst[i]->b = mems[size_t(i)];
    for (int i = 0; i < 0x1000; ++i) palette_w(i, pal_.w(size_t(i)));
    last_vib_ = vibration_;
    return true;
}

// ---------------------------------------------------------------------------
// Sprites (MAME get_sprite_info; drawn in list order)
// ---------------------------------------------------------------------------
void HotChase::list_sprites(std::vector<Sprite>& out) const
{
    out.clear();
    for (int n = 0; n < 256; ++n) {
        const size_t o = size_t(n) * 8;
        const uint16_t w0 = spriteram_.w(o);
        if (w0 == 0xffff) break;
        Sprite s{};
        s.y = w0 & 0xff;
        const int total_h = (w0 >> 8) - s.y;
        if (total_h < 1) continue;
        const uint16_t w1 = spriteram_.w(o + 1), w2 = spriteram_.w(o + 2), w3 = spriteram_.w(o + 3), w4 = spriteram_.w(o + 4);
        const uint16_t w7 = spriteram_.w(o + 7);
        s.x = w1 & 0x1ff;
        int bank = w1 >> 10;
        if (bank == 0x3f) continue;
        if (bank >= 48) bank -= 48;               // 0x30 banks of ROM, mirrored
        int tile_w = w2 & 0xff;
        if (tile_w < 1) continue;
        s.shadow = (w2 & 0x4000) != 0;
        const int code = w3, zoom = w4;
        s.pal = (w7 & 0xff) << 4;
        int64_t gfx = (int64_t(bank) << 15) + (code & 0x7fff);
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
}

void HotChase::dump_sprites(FILE* f) const
{
    std::vector<Sprite> v;
    list_sprites(v);
    for (const auto& s : v) {
        const int bottom = std::clamp(s.y + s.total_h - 1, 0, SCREEN_H - 1);
        std::fprintf(f, "  ground inv %.3f  spr %3d key %02x x %4d y %4d w %3d h %3d tile %3dx%3d pal %03x %s%s%s\n", double(line_inv_[bottom]),
                     s.index, s.key, s.x, s.y, s.total_w, s.total_h, s.tile_w, s.tile_h, s.pal, s.flipx ? "fx " : "", s.flipy ? "fy " : "",
                     s.shadow ? "shadow" : "");
    }
}

void HotChase::dump_road(FILE* f) const
{
    std::fprintf(f, "irqctrl %02x vib %02x\n", irqctrl_, vibration_);
    auto ctl = [&](const char* n, const konami::K051316& k) {
        std::fprintf(f, "%s ctrl:", n);
        for (int i = 0; i < 14; ++i) std::fprintf(f, " %02x", k.ctrl()[i]);
        std::fprintf(f, "\n");
    };
    ctl("bg", bg_);
    ctl("fg", fg_);
    if (std::getenv("VP_HC_FG"))
        for (int r = 0; r < 6; ++r) {
            std::fprintf(f, "fg %2d:", r);
            for (int c = 0; c < 32; ++c) std::fprintf(f, " %02x/%02x", fg_.read(r * 32 + c), fg_.read(0x400 + r * 32 + c));
            std::fprintf(f, "\n");
        }
    if (std::getenv("VP_HC_PAL"))
        for (int c = 0x10; c < 0x1a; ++c) {
            std::fprintf(f, "pal %02x:", c);
            for (int i = 0; i < 16; ++i) std::fprintf(f, " %04x", pal_.w(size_t(c * 16 + i)));
            std::fprintf(f, "\n");
        }
    if (std::getenv("VP_HC_STRIPS"))
        for (int row = 0; row < 512; row += 8)
            std::fprintf(f, "strip %3d: %4d..%4d w %4d\n", row, strip_l_[row], strip_r_[row], strip_r_[row] - strip_l_[row]);
    for (int y = 0; y < SCREEN_H; y += 4) {
        const uint32_t code = (uint32_t(road_ram_.w(size_t(y) * 2)) << 16) | road_ram_.w(size_t(y) * 2 + 1);
        std::fprintf(f, "  line %3d  row %3u col %u scroll %4u  raw %08x inv %.3f\n", y, code & 0x1ff, (code >> 20) & 15,
                     ((code >> 10) & 0x1ff) * 2, code, line_inv_[y]);
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
float HotChase::road_row_inv(int row) const
{
    // the road row is 2.667 * (row + 7.5) pixels wide; the player's car
    // stands on row ~193 (screen line ~196)
    return (float(row) + 7.5f) / 200.5f;
}

void HotChase::begin_render(const stereo::Settings&)
{
    rgb_ = pens_;
    road_active_ = false;
    for (int y = 0; y < SCREEN_H; ++y) {
        const uint32_t code = (uint32_t(road_ram_.w(size_t(y) * 2)) << 16) | road_ram_.w(size_t(y) * 2 + 1);
        const int row = int(code & 0x1ff);
        line_inv_[y] = strip_l_[row] >= 0 ? road_row_inv(row) : 0.0f;
        road_active_ = road_active_ || line_inv_[y] > 0.0f;
    }
    if (!(irqctrl_ & 0x40)) road_active_ = false;
    horizon_inv_ = stereo::INV_NEAR_BG;
    for (int y = 0; y < SCREEN_H; ++y)
        if (line_inv_[y] > 0.0f) { horizon_inv_ = std::max(stereo::INV_NEAR_BG, line_inv_[y]); break; }
    list_sprites(frame_sprites_);
    bg_x_ = bg_.xform();
    fg_x_ = fg_.xform();
    fb_ = Feedback{};
    if (road_active_)
        road_feel(SCREEN_H, SCREEN_W * 0.5f, float(SCREEN_W),
                  [&](int y, float& l, float& r) {
                      const uint32_t code = (uint32_t(road_ram_.w(size_t(y) * 2)) << 16) | road_ram_.w(size_t(y) * 2 + 1);
                      const int row = int(code & 0x1ff);
                      if (surf_l_[row] < 0) return false;
                      const int scroll = int((code >> 10) & 0x1ff) * 2;
                      // screen x of line pixel p: ((p - scroll) & 0x3ff) - 352
                      l = float(((surf_l_[row] - scroll) & 0x3ff) - 352);
                      r = float(((surf_r_[row] - scroll) & 0x3ff) - 352);
                      if (r < l) return false; // wrapped across the line end
                      l = std::max(0.0f, l);
                      r = std::min(float(SCREEN_W - 1), r);
                      return r > l;
                  },
                  [&](int y) { return line_inv_[y]; }, fb_);
}

std::string HotChase::stereo_debug() const
{
    char b[80];
    std::snprintf(b, sizeof b, "road active=%d", road_active_ ? 1 : 0);
    return b;
}

Feedback HotChase::feedback() const
{
    Feedback f = fb_;
    f.speed_kmh = float(ram_b_.r16(0x104c)) / 6.03f; // matches the HUD speed
    f.top_kmh = 320.0f;
    f.rumble = vib_level_;
    return f;
}

void HotChase::render(const RenderOptions& opt, Image& out)
{
    const int s = std::clamp(opt.scale, 1, 16);
    const int W = SCREEN_W * s, H = SCREEN_H * s;
    out.resize(W, H);
    uint32_t* px = out.px.data();
    std::fill(out.px.begin(), out.px.end(), 0xff000000u);
    if (!(irqctrl_ & 0x40)) return;
    const stereo::Eye e = road_active_ ? opt.eye : stereo::Eye{};
    auto shift_of = [&](float inv) { return e.shift_px(inv, s); };
    const int sh_far = shift_of(stereo::INV_FAR), sh_hud = shift_of(e.inv_hud);

    // ---- K051316 layers, sampled at the output resolution. Map positions
    //      are stepped in 16.24 fixed point; the tile under the beam is
    //      cached while it does not change.
    auto draw_roz = [&](const konami::K051316& k, const konami::K051316::Xform& t, int shift, auto cb) {
        const bool wrap = k.wrap();
        const int64_t stx = (t.xx << 8) / s, sty = (t.xy << 8) / s;
        for (int Y = 0; Y < H; ++Y) {
            uint32_t* row = px + size_t(Y) * W;
            const int64_t xs = int64_t(-shift), ys = int64_t(Y);
            int64_t mx = (t.sx << 8) + ((t.xx << 8) * xs + (t.yx << 8) * ys) / s;
            int64_t my = (t.sy << 8) + ((t.xy << 8) * xs + (t.yy << 8) * ys) / s;
            int cached = -1;
            const uint8_t* tp = nullptr;
            int pal = 0;
            bool fx = false, fy = false;
            for (int X = 0; X < W; ++X, mx += stx, my += sty) {
                int x = int(mx >> 24), y = int(my >> 24);
                if (wrap) { x &= 511; y &= 511; }
                else if (unsigned(x) > 511u || unsigned(y) > 511u) continue;
                const int idx = (y >> 4) * 32 + (x >> 4);
                if (idx != cached) {
                    cached = idx;
                    int code = k.ram_code(idx), color = k.ram_color(idx);
                    fx = k.flipx_enabled() && (color & 0x40);
                    fy = k.flipy_enabled() && (color & 0x80);
                    cb(code, color);
                    tp = k.tile_pixels(code);
                    pal = color * 16;
                }
                if (!tp) continue;
                const int pxl = fx ? 15 - (x & 15) : (x & 15), pyl = fy ? 15 - (y & 15) : (y & 15);
                const int p = tp[pyl * 16 + pxl];
                if (p) row[X] = rgb_[size_t((pal + p) & 0x17ff)];
            }
        }
    };
    draw_roz(bg_, bg_x_, sh_far, [](int& code, int& color) {
        code |= (color & 0x03) << 8;
        color = (color & 0xfc) >> 2;
    });

    // ---- road: one 1024-pixel line per screen line, pen 0 transparent
    for (int y = 0; y < SCREEN_H; ++y) {
        const uint32_t code = (uint32_t(road_ram_.w(size_t(y) * 2)) << 16) | road_ram_.w(size_t(y) * 2 + 1);
        const int row = int(code & 0x1ff);
        if (strip_l_[row] < 0) continue;
        const int color = int((code >> 20) & 15);
        const int scroll = int((code >> 10) & 0x1ff) * 2;
        const int shift = shift_of(line_inv_[y]);
        const uint32_t* pal = rgb_.data() + 0x700 + color * 16;
        // native pixels -64 .. 383 cover any stereo shift
        uint8_t line[448];
        for (int n = 0; n < 448; ++n) line[n] = uint8_t(road_pixel(row, (n - 64 + 352 + scroll) & 0x3ff));
        for (int X = 0; X < W; ++X) {
            const int n = floor_div(X - shift, s) + 64;
            if (n < 0 || n >= 448) continue;
            const int pix = line[n];
            if (!pix) continue;
            for (int yy = y * s; yy < (y + 1) * s; ++yy) px[size_t(yy) * W + X] = pal[pix];
        }
    }

    // ---- sprites in list order
    const bool depth = !e.mono() && road_active_;
    for (const Sprite& sp : frame_sprites_) {
        const int bottom = std::clamp(sp.y + sp.total_h - 1, 0, SCREEN_H - 1);
        // Hot Chase gives sprites no depth key and switches graphics sets
        // with distance, so where a sprite meets the road says how far it
        // is. Things in the air (helicopters) go by their drawn width:
        // against the scenery on the road, inverse depth ~ width / 190.
        float inv = line_inv_[bottom];
        if (inv <= 0.0f) inv = std::clamp(float(sp.total_w) / 190.0f, horizon_inv_, 1.2f);
        const int shift = depth ? shift_of(inv) : 0;
        const int x0 = sp.flipx ? sp.x + 1 : sp.x - 1;
        const int64_t fdx = (int64_t(sp.tile_w) << 20) / sp.total_w;
        const int64_t fdy = (int64_t(sp.tile_h) << 20) / sp.total_h;
        const uint32_t* pal = rgb_.data() + (sp.pal & 0xff0);
        const int yA = sp.y, yB = sp.y + sp.total_h;
        for (int Y = std::max(0, yA * s); Y < std::min(H, yB * s); ++Y) {
            const int64_t ry = int64_t(Y) - int64_t(yA) * s;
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
                if (sp.shadow && p == 0xa) {
                    // MAME switches the pen to its darker copy (about a quarter)
                    const uint32_t c = dst[X];
                    dst[X] = 0xff000000u | ((c >> 2) & 0x3f3f3f);
                } else {
                    dst[X] = pal[p];
                }
            }
        }
    }

    // ---- text / HUD layer (second K051316, no wrap)
    draw_roz(fg_, fg_x_, sh_hud, [](int& code, int& color) { color = ((color & 0x3f) << 1) | ((code & 0x80) >> 7); });
}

} // namespace vp
