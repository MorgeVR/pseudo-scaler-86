#include <vector>
#include <memory>
#include <cstdint>
#include "machines/namco/namcos2_sound.h"

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>

#include "ymfm_opm.h"

namespace vp::namco {

// ---------------------------------------------------------------------------
// C140 (MAME c140.cpp)
// ---------------------------------------------------------------------------
void C140::reset()
{
    if (!tbl_) {
        // companded PCM table (verified from Wii Virtual Console Arcade Starblade)
        for (int i = 0; i < 256; i++) {
            const int j = int8_t(i);
            const int s1 = j & 7;
            const int s2 = std::abs(j >> 3) & 31;
            int v = (0x80 << s1) & 0xff00;
            v += s2 << (s1 ? s1 + 3 : 4);
            if (j < 0) v = -v;
            pcmtbl_[i] = int16_t(v);
        }
        tbl_ = true;
    }
    std::memset(reg_, 0, sizeof reg_);
    for (auto& v : v_) v = Voice{};
    int1_ = false;
    timer_left_ = -1;
}

// Namco System 2 voice ROM wiring (MAME namcos2_state::c140_rom_r)
uint16_t C140::rom_word(uint32_t offset) const
{
    if (!rom_ || rom_->empty()) return 0;
    const auto w16 = [&](uint32_t i) -> uint16_t {
        const size_t b = (size_t(i) * 2) % rom_->size();
        return uint16_t(((*rom_)[b] << 8) | (*rom_)[b + 1]);
    };
    const int romsel = (offset >> 21) & 1;
    const bool lsb_en = !((offset >> 20) & 1);
    const bool lsb_swap = !((offset >> 19) & 1);
    offset &= 0x7ffff;
    uint16_t ret = w16((uint32_t(romsel) << 19) | offset) & 0xff00;
    if (lsb_en) {
        uint8_t lsb = uint8_t(w16(offset) & 0xff);
        if (lsb_swap) lsb = uint8_t(lsb << 4);
        ret |= (lsb & 0xf0);
    }
    return ret;
}

uint8_t C140::read(int off) const
{
    off &= 0x1ff;
    uint8_t data = reg_[off];
    if ((off & 0xf) == 0x5 && off < 0x180) data = uint8_t((v_[off >> 4].key ? 0x40 : 0x00) | (reg_[off] & 0x3f));
    else if (off == 0x1f8) data++;
    return data;
}

void C140::write(int off, uint8_t data)
{
    off &= 0x1ff;
    reg_[off] = data;
    if (off < 0x180) {
        Voice& v = v_[off >> 4];
        if ((off & 0xf) == 0x5) {
            if ((data & 0x80) || ((data & 0x40) && v.key)) {
                const uint8_t* r = &reg_[off & 0x1f0];
                v.key = 1;
                v.ptoffset = v.pos = v.lastdt = v.prevdt = v.dltdt = 0;
                v.bank = r[4];
                v.mode = data;
                v.loop = (r[10] << 8) | r[11];
                v.start = (r[6] << 8) | r[7];
                v.end = (r[8] << 8) | r[9];
            } else {
                v.key = 0;
            }
        }
        return;
    }
    switch (off) {
        case 0x1fa: // set INT1 timer
            int1_ = false;
            if (reg_[0x1fe] & 1) timer_left_ = (reg_[0x1f8] + 1) * 2;
            break;
        case 0x1fe: // enable INT1 timer
            if (data & 1) {
                // kyukaidk and marvlandj want the first interrupt immediately
                if (timer_left_ < 0) int1_ = true;
            } else {
                int1_ = false;
                timer_left_ = -1;
            }
            break;
        default: break;
    }
}

void C140::tick_timer(int ticks)
{
    if (timer_left_ < 0) return;
    timer_left_ -= ticks;
    if (timer_left_ <= 0) { timer_left_ = -1; int1_ = true; }
}

void C140::sample(int& outl, int& outr)
{
    // the output runs at the chip clock: pbase = 2
    int lmix = 0, rmix = 0;
    for (int i = 0; i < VOICES; ++i) {
        Voice& v = v_[i];
        if (!v.key) continue;
        const uint8_t* r = &reg_[i * 16];
        const int frequency = (r[2] << 8) | r[3];
        if (frequency == 0) continue;
        const int delta = frequency * 2;
        const int lvol = (r[1] * 32) / VOICES;
        const int rvol = (r[0] * 32) / VOICES;
        const int st = v.start, sz = v.end - st;
        const int base = (v.bank << 16) + st;
        v.ptoffset += delta;
        const int cnt = (v.ptoffset >> 16) & 0x7fff;
        v.ptoffset &= 0xffff;
        v.pos += cnt;
        if (v.pos >= sz) {
            if (v.mode & 0x10) v.pos = v.loop - st;
            else { v.key = 0; continue; }
        }
        if (cnt) {
            const uint16_t s = rom_word(uint32_t(base + v.pos)) & 0xfff0;
            v.prevdt = v.lastdt;
            v.lastdt = ((v.mode & 0x08) ? pcmtbl_[(s >> 8) & 0xff] : int16_t(s)) >> 4;
            v.dltdt = v.lastdt - v.prevdt;
        }
        const int dt = ((v.dltdt * v.ptoffset) >> 16) + v.prevdt;
        lmix += (dt * lvol) >> (5 + 4);
        rmix += (dt * rvol) >> (5 + 4);
    }
    // MAME: stream.put_int_clamp(..., 32768 / 8)
    outl = std::clamp(lmix * 8, -32768, 32767);
    outr = std::clamp(rmix * 8, -32768, 32767);
}

void C140::save(StateWriter& w) const
{
    w.bytes(reg_, sizeof reg_);
    w.bytes(v_, sizeof v_);
    w.put(int1_);
    w.put(timer_left_);
}

void C140::load(StateReader& r)
{
    r.bytes(reg_, sizeof reg_);
    r.bytes(v_, sizeof v_);
    r.get(int1_);
    r.get(timer_left_);
}

// ---------------------------------------------------------------------------
// YM2151 glue
// ---------------------------------------------------------------------------
struct Namcos2Sound::YM : ymfm::ymfm_interface {
    ymfm::ym2151 chip;
    int64_t timer_left[2] = {-1, -1};   // in YM clocks
    YM() : chip(*this) {}
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override { timer_left[tnum & 1] = duration < 0 ? -1 : duration; }
    void ymfm_update_irq(bool) override {} // not wired on System 2
    void advance(int clocks)
    {
        for (int t = 0; t < 2; ++t) {
            if (timer_left[t] < 0) continue;
            timer_left[t] -= clocks;
            if (timer_left[t] <= 0) { timer_left[t] = -1; m_engine->engine_timer_expired(uint32_t(t)); }
        }
    }
};

Namcos2Sound::Namcos2Sound() : ym_(std::make_unique<YM>()) {}
Namcos2Sound::~Namcos2Sound() = default;

void Namcos2Sound::attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* voices, uint8_t* dpram)
{
    prog_ = program;
    c140_.attach(voices);
    dpram_ = dpram;
}

void Namcos2Sound::reset()
{
    std::memset(ram_, 0, sizeof ram_);
    bank_ = 0;
    in_reset_ = true;
    budget_ = 0;
    irq_acc_ = c140_acc_ = 0;
    ym_acc_ = 0;
    c140_l_ = c140_r_ = c140_pl_ = c140_pr_ = 0;
    ym_->chip.reset();
    ym_->timer_left[0] = ym_->timer_left[1] = -1;
    c140_.reset();
    out_.clear();
    cpu_.reset();
}

void Namcos2Sound::set_reset_line(bool asserted)
{
    if (!asserted && in_reset_) cpu_.reset();
    in_reset_ = asserted;
}

uint8_t Namcos2Sound::read(uint16_t a)
{
    if (a < 0x4000) {
        if (!prog_ || prog_->empty()) return 0xff;
        const size_t banks = prog_->size() / 0x4000;
        return (*prog_)[size_t(bank_ % int(banks)) * 0x4000 + a];
    }
    if (a >= 0xc000) return prog_ && a - 0xc000u < prog_->size() ? (*prog_)[a - 0xc000] : 0xff;
    if (a >= 0x8000 && a < 0xa000) return ram_[a - 0x8000];
    if (a >= 0x7000 && a < 0x8000) return dpram_ ? dpram_[a & 0x7ff] : 0xff;
    if (a >= 0x5000 && a < 0x7000) return c140_.read(a & 0x1ff);
    if (a == 0x4000 || a == 0x4001) return ym_->chip.read(a & 1);
    return 0xff;
}

void Namcos2Sound::write(uint16_t a, uint8_t v)
{
    if (a >= 0x8000 && a < 0xa000) { ram_[a - 0x8000] = v; return; }
    if (a >= 0x7000 && a < 0x8000) { if (dpram_) dpram_[a & 0x7ff] = v; return; }
    if (a >= 0x5000 && a < 0x7000) {
        const bool was = c140_.int1();
        c140_.write(a & 0x1ff, v);
        if (!c140_.int1()) cpu_.clear_firq();
        else if (!was) cpu_.firq_hold();
        return;
    }
    if (a == 0x4000 || a == 0x4001) { ym_->chip.write(a & 1, v); return; }
    if (a == 0xc000 || a == 0xc001) { bank_ = v >> 4; return; }
}

void Namcos2Sound::advance(int cycles)
{
    // C140: one sample (and timer tick) every 96 CPU cycles (21.333 kHz)
    c140_acc_ += cycles;
    while (c140_acc_ >= 96) {
        c140_acc_ -= 96;
        const bool was = c140_.int1();
        c140_.tick_timer(1);
        if (!was && c140_.int1()) cpu_.firq_hold();
        c140_pl_ = c140_l_;
        c140_pr_ = c140_r_;
        c140_.sample(c140_l_, c140_r_);
    }
    // YM2151 samples (clock / 64), with the C140 interpolated to that rate
    ym_acc_ += int64_t(cycles) * YM_CLOCK;
    const int64_t per_sample = int64_t(CPU_CLOCK) * 64;
    while (ym_acc_ >= per_sample) {
        ym_acc_ -= per_sample;
        ym_->advance(64);
        ymfm::ym2151::output_data o;
        ym_->chip.generate(&o, 1);
        const float f = float(c140_acc_) / 96.0f;
        const float cl = float(c140_pl_) + (float(c140_l_ - c140_pl_)) * f;
        const float cr = float(c140_pr_) + (float(c140_r_ - c140_pr_)) * f;
        // MAME finallap: C140 0.75 and YM2151 0.80 to each side
        const float l = float(o.data[0]) * 0.80f + cl * 0.75f;
        const float r = float(o.data[1]) * 0.80f + cr * 0.75f;
        out_.push_back(int16_t(std::clamp(l, -32768.0f, 32767.0f)));
        out_.push_back(int16_t(std::clamp(r, -32768.0f, 32767.0f)));
    }
}

void Namcos2Sound::run(int cycles)
{
    budget_ += cycles;
    if (in_reset_ || !prog_) { advance(budget_); budget_ = 0; return; }
    const int irq_period = CPU_CLOCK / 120;
    int done = 0;
    while (done < budget_) {
        const int c = cpu_.step();
        irq_acc_ += c;
        if (irq_acc_ >= irq_period) { irq_acc_ -= irq_period; cpu_.irq_hold(); }
        advance(c);
        done += c;
    }
    budget_ -= done;
}

void Namcos2Sound::take_samples(std::vector<int16_t>& out)
{
    out.insert(out.end(), out_.begin(), out_.end());
    out_.clear();
}

std::vector<uint8_t> Namcos2Sound::save() const
{
    StateWriter w;
    w.blob(cpu_.save());
    w.bytes(ram_, sizeof ram_);
    w.put(bank_); w.put(in_reset_); w.put(budget_); w.put(irq_acc_); w.put(c140_acc_); w.put(ym_acc_);
    w.put(c140_l_); w.put(c140_r_); w.put(c140_pl_); w.put(c140_pr_);
    w.put(ym_->timer_left);
    c140_.save(w);
    std::vector<uint8_t> ymdata;
    ymfm::ymfm_saved_state ss(ymdata, true);
    ym_->chip.save_restore(ss);
    w.blob(ymdata);
    return w.data;
}

bool Namcos2Sound::load(const std::vector<uint8_t>& v)
{
    StateReader r(v);
    std::vector<uint8_t> c, ymdata;
    r.blob(c);
    r.bytes(ram_, sizeof ram_);
    r.get(bank_); r.get(in_reset_); r.get(budget_); r.get(irq_acc_); r.get(c140_acc_); r.get(ym_acc_);
    r.get(c140_l_); r.get(c140_r_); r.get(c140_pl_); r.get(c140_pr_);
    r.get(ym_->timer_left);
    c140_.load(r);
    r.blob(ymdata);
    if (!r.ok || !cpu_.load(c)) return false;
    ymfm::ymfm_saved_state ss(ymdata, false);
    ym_->chip.save_restore(ss);
    return true;
}

} // namespace vp::namco
