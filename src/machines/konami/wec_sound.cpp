#include <vector>
#include <memory>
#include <cstdint>
#include "machines/konami/wec_sound.h"

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cstdlib>

#include "ymfm_opm.h"

namespace vp::konami {

static uint8_t port_rd(z80*, uint8_t) { return 0xff; }
static void port_wr(z80*, uint8_t, uint8_t) {}

// ---------------------------------------------------------------------------
// K007232 (MAME k007232.cpp)
// ---------------------------------------------------------------------------
void K007232::reset()
{
    for (auto& c : ch_) c = Ch{};
    ch_[0].vol[0] = 255; // channel A -> output A, channel B -> output B
    ch_[1].vol[1] = 255;
    std::memset(reg_, 0, sizeof reg_);
}

void K007232::write(int r, uint8_t v)
{
    if (r < 0 || r > 13) return;
    reg_[r] = v;
    if (r >= 12) return; // 12: external port (volume), 13: loop flags
    Ch& c = ch_[r >= 6 ? 1 : 0];
    const int b = r >= 6 ? 6 : 0;
    switch (r - b) {
        case 0: case 1: c.step = (uint32_t(reg_[b + 1] & 0x0f) << 8) | reg_[b]; break;
        case 2: case 3: case 4: c.start = (uint32_t(reg_[b + 4] & 1) << 16) | (uint32_t(reg_[b + 3]) << 8) | reg_[b + 2]; break;
        case 5: start(b ? 1 : 0); break;
    }
}

void K007232::read(int r)
{
    if (r == 5 || r == 11) start(r == 11 ? 1 : 0);
}

void K007232::start(int ch)
{
    Ch& c = ch_[ch];
    if (c.start < (1u << 17)) {
        c.play = true;
        c.addr = c.start;
        c.counter = 0x1000;
    }
}

void K007232::sample(int& out_a, int& out_b)
{
    out_a = out_b = 0;
    for (int i = 0; i < 2; ++i) {
        Ch& c = ch_[i];
        if (!c.play) continue;
        uint32_t addr = c.addr & 0x1ffff;
        while (c.counter <= c.step) {
            if (addr >= (1u << 17) || (rom_at(i, addr++) & 0x80)) {
                if (reg_[13] & (1 << i)) addr = c.start;   // loop
                else { c.play = false; break; }
            }
            c.counter += 0x1000 - c.step;
        }
        c.addr = addr;
        if (!c.play) continue;
        c.counter -= 32;
        const int out = (rom_at(i, addr) & 0x7f) - 0x40;
        out_a += out * c.vol[0] * 2;
        out_b += out * c.vol[1] * 2;
    }
}

void K007232::save(StateWriter& w) const { w.bytes(ch_, sizeof ch_); w.bytes(reg_, sizeof reg_); }
void K007232::load(StateReader& r) { r.bytes(ch_, sizeof ch_); r.bytes(reg_, sizeof reg_); }

// ---------------------------------------------------------------------------
// YM2151 glue
// ---------------------------------------------------------------------------
struct WecSound::YM : ymfm::ymfm_interface {
    ymfm::ym2151 chip;
    int64_t timer_left[2] = {-1, -1};
    YM() : chip(*this) {}
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override { timer_left[tnum & 1] = duration < 0 ? -1 : duration; }
    void ymfm_update_irq(bool) override {} // not wired on this board
    void timer_expired(int t) { m_engine->engine_timer_expired(uint32_t(t)); }
};

WecSound::WecSound() : ym_(std::make_unique<YM>()) {}
WecSound::~WecSound() = default;

void WecSound::attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* samples)
{
    prog_ = program;
    pcm_.attach(samples);
}

void WecSound::init_z80()
{
    z80_init(&z_);
    z_.read_byte = &WecSound::rd;
    z_.write_byte = &WecSound::wr;
    z_.port_in = &port_rd;
    z_.port_out = &port_wr;
    z_.userdata = this;
}

void WecSound::reset()
{
    init_z80();
    std::memset(ram_, 0, sizeof ram_);
    latch_ = 0;
    std::memset(math_, 0, sizeof math_);
    mul_ = quot_ = rem_ = 0;
    in_reset_ = false;
    budget_ = 0;
    ym_->chip.reset();
    ym_->timer_left[0] = ym_->timer_left[1] = -1;
    ym_frac_ = 0;
    pcm_.reset();
    pcm_.set_bank(0, 1); // MAME machine_reset
    pcm_l_ = pcm_r_ = 0;
    pcm_phase_ = false;
    dc_ = 0.0f;
    out_.clear();
}

void WecSound::set_reset_line(bool asserted)
{
    if (!asserted && in_reset_) init_z80();
    in_reset_ = asserted;
}

uint8_t WecSound::rd(void* u, uint16_t a)
{
    auto& s = *static_cast<WecSound*>(u);
    if (a < 0x8000) return a < s.prog_->size() ? (*s.prog_)[a] : 0xff;
    if (a < 0x8400) return s.ram_[a - 0x8000];
    if (a >= 0x9000 && a <= 0x9007) {
        switch (a & 7) {
            case 0: return uint8_t(s.mul_);
            case 1: return uint8_t(s.mul_ >> 8);
            case 2: return uint8_t(s.rem_);
            case 3: return uint8_t(s.rem_ >> 8);
            case 4: return uint8_t(s.quot_);
            case 5: return uint8_t(s.quot_ >> 8);
            default: return 0;
        }
    }
    if (a == 0xa000) return s.latch_;
    if (a >= 0xb000 && a <= 0xb00d) { s.pcm_.read(a - 0xb000); return 0; }
    if (a == 0xc000 || a == 0xc001) return s.ym_->chip.read(a & 1);
    return 0xff;
}

void WecSound::wr(void* u, uint16_t a, uint8_t v)
{
    auto& s = *static_cast<WecSound*>(u);
    if (a >= 0x8000 && a < 0x8400) { s.ram_[a - 0x8000] = v; return; }
    if (a >= 0x9000 && a <= 0x9007) { // K007452 multiplier / divider
        const int o = a & 7;
        if (o < 6) s.math_[o] = v;
        if (o == 1) s.mul_ = uint16_t(uint16_t(s.math_[0]) * s.math_[1]);
        else if (o == 5) {
            const uint16_t dividend = uint16_t((s.math_[4] << 8) | s.math_[5]);
            const uint16_t divisor = uint16_t((s.math_[2] << 8) | s.math_[3]);
            if (!divisor) { s.quot_ = 0xffff; s.rem_ = 0; }
            else { s.quot_ = uint16_t(dividend / divisor); s.rem_ = uint16_t(dividend % divisor); }
        }
        return;
    }
    if (a >= 0xb000 && a <= 0xb00d) {
        const int r = a - 0xb000;
        s.pcm_.write(r, v);
        if (r == 12) { // volume port (MAME wecleman_volume_callback)
            s.pcm_.set_volume(0, (v >> 4) * 0x11, 0);
            s.pcm_.set_volume(1, 0, (v & 0x0f) * 0x11);
        }
        return;
    }
    if (a == 0xc000 || a == 0xc001) { s.ym_->chip.write(a & 1, v); return; }
    if (a == 0xf000) { s.pcm_.set_bank(0, ~v & 1); return; } // banks channel B (MAME wecleman_K007232_bank_w)
}

void WecSound::advance(int clocks)
{
    while (clocks > 0) {
        int step = clocks;
        for (int t = 0; t < 2; ++t)
            if (ym_->timer_left[t] >= 0 && ym_->timer_left[t] < step) step = int(std::max<int64_t>(ym_->timer_left[t], 1));
        step = std::min<int>(step, int(64 - ym_frac_));
        for (int t = 0; t < 2; ++t) {
            if (ym_->timer_left[t] < 0) continue;
            ym_->timer_left[t] -= step;
            if (ym_->timer_left[t] <= 0) { ym_->timer_left[t] = -1; ym_->timer_expired(t); }
        }
        ym_frac_ += step;
        if (ym_frac_ >= 64) {
            ym_frac_ -= 64;
            // K007232 runs at clock / 128: one sample every second YM2151 sample
            pcm_phase_ = !pcm_phase_;
            if (pcm_phase_) pcm_.sample(pcm_l_, pcm_r_);
            ymfm::ym2151::output_data o;
            ym_->chip.generate(&o, 1);
            // MAME: YM2151 0.85 per side; both K007232 outputs to both sides at 0.20
            const float pcm = float(pcm_l_ + pcm_r_) * 0.20f;
            float l = float(o.data[0]) * 0.85f + pcm;
            float r = float(o.data[1]) * 0.85f + pcm;
            out_.push_back(int16_t(std::clamp(l, -32768.0f, 32767.0f)));
            out_.push_back(int16_t(std::clamp(r, -32768.0f, 32767.0f)));
        }
        clocks -= step;
    }
}

void WecSound::run(int cycles)
{
    budget_ += cycles;
    if (in_reset_ || !prog_) { advance(budget_); budget_ = 0; return; }
    int done = 0;
    while (done < budget_) {
        const unsigned long before = z_.cyc;
        z80_step(&z_);
        const int d = int(z_.cyc - before);
        advance(d);
        done += d;
    }
    budget_ -= done;
}

void WecSound::take_samples(std::vector<int16_t>& out)
{
    out.insert(out.end(), out_.begin(), out_.end());
    out_.clear();
}

std::vector<uint8_t> WecSound::save() const
{
    StateWriter w;
    w.put(z_);
    w.bytes(ram_, sizeof ram_);
    w.put(latch_);
    w.bytes(math_, sizeof math_);
    w.put(mul_); w.put(quot_); w.put(rem_);
    w.put(in_reset_);
    w.put(budget_);
    w.put(ym_frac_);
    w.put(ym_->timer_left);
    pcm_.save(w);
    w.put(pcm_l_); w.put(pcm_r_); w.put(pcm_phase_);
    std::vector<uint8_t> ymdata;
    ymfm::ymfm_saved_state ss(ymdata, true);
    ym_->chip.save_restore(ss);
    w.blob(ymdata);
    return w.data;
}

bool WecSound::load(const std::vector<uint8_t>& v)
{
    StateReader r(v);
    z80 z;
    r.get(z);
    r.bytes(ram_, sizeof ram_);
    r.get(latch_);
    r.bytes(math_, sizeof math_);
    r.get(mul_); r.get(quot_); r.get(rem_);
    r.get(in_reset_);
    r.get(budget_);
    r.get(ym_frac_);
    r.get(ym_->timer_left);
    pcm_.load(r);
    r.get(pcm_l_); r.get(pcm_r_); r.get(pcm_phase_);
    std::vector<uint8_t> ymdata;
    r.blob(ymdata);
    if (!r.ok) return false;
    z.read_byte = &WecSound::rd;
    z.write_byte = &WecSound::wr;
    z.port_in = &port_rd;
    z.port_out = &port_wr;
    z.userdata = this;
    z_ = z;
    ymfm::ymfm_saved_state ss(ymdata, false);
    ym_->chip.save_restore(ss);
    return true;
}

} // namespace vp::konami
