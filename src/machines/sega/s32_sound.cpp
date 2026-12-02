#include <functional>
#include <vector>
#include <memory>
#include <cstdint>
#include "machines/sega/s32_sound.h"

#include <algorithm>
#include <cstring>

#include "ymfm_opn.h"

namespace vp::sega {

// ---------------------------------------------------------------------------
// RF5C68 (MAME rf5c68.cpp)
// ---------------------------------------------------------------------------
void RF5C68::reset()
{
    for (auto& c : ch_) c = Chan{};
    cbank_ = 0;
    wbank_ = 0;
    enable_ = 0;
    // MAME segas32: sound RAM starts at 0xff (f1en needs it)
    std::memset(ram_, 0xff, sizeof ram_);
}

void RF5C68::reg_w(int off, uint8_t data)
{
    Chan& chan = ch_[cbank_];
    switch (off) {
        case 0x00: chan.env = data; break;
        case 0x01: chan.pan = data; break;
        case 0x02: chan.step = uint16_t((chan.step & 0xff00) | data); break;
        case 0x03: chan.step = uint16_t((chan.step & 0x00ff) | (data << 8)); break;
        case 0x04: chan.loopst = uint16_t((chan.loopst & 0xff00) | data); break;
        case 0x05: chan.loopst = uint16_t((chan.loopst & 0x00ff) | (data << 8)); break;
        case 0x06:
            chan.start = data;
            if (!chan.enable) chan.addr = uint32_t(chan.start) << (8 + 11);
            break;
        case 0x07:
            enable_ = (data >> 7) & 1;
            if (data & 0x40) cbank_ = data & 7;
            else wbank_ = uint16_t((data & 0xf) << 12);
            break;
        case 0x08:
            for (int i = 0; i < 8; i++) {
                ch_[i].enable = (~data >> i) & 1;
                if (!ch_[i].enable) ch_[i].addr = uint32_t(ch_[i].start) << (8 + 11);
            }
            break;
        default: break;
    }
}

void RF5C68::sample(int& outl, int& outr)
{
    outl = outr = 0;
    if (!enable_) return;
    int l = 0, r = 0;
    for (Chan& chan : ch_) {
        if (!chan.enable) continue;
        const int lv = (chan.pan & 0x0f) * chan.env;
        const int rv = ((chan.pan >> 4) & 0x0f) * chan.env;
        int s = ram_[(chan.addr >> 11) & 0xffff];
        if (s == 0xff) {
            chan.addr = uint32_t(chan.loopst) << 11;
            s = ram_[(chan.addr >> 11) & 0xffff];
            if (s == 0xff) continue;
        }
        chan.addr += chan.step;
        if (s & 0x80) {
            s &= 0x7f;
            l += (s * lv) >> 5;
            r += (s * rv) >> 5;
        } else {
            l -= (s * lv) >> 5;
            r -= (s * rv) >> 5;
        }
    }
    // 10-bit output
    outl = std::clamp(l & ~0x3f, -32768, 32767);
    outr = std::clamp(r & ~0x3f, -32768, 32767);
}

void RF5C68::save(StateWriter& w) const
{
    w.bytes(ch_, sizeof ch_);
    w.put(cbank_); w.put(enable_); w.put(wbank_);
    w.bytes(ram_, sizeof ram_);
}

void RF5C68::load(StateReader& r)
{
    r.bytes(ch_, sizeof ch_);
    r.get(cbank_); r.get(enable_); r.get(wbank_);
    r.bytes(ram_, sizeof ram_);
}

// ---------------------------------------------------------------------------
// YM3438 glue
// ---------------------------------------------------------------------------
struct S32Sound::YM : ymfm::ymfm_interface {
    ymfm::ym3438 chip;
    int64_t timer_left[2] = {-1, -1};
    bool irq = false;
    std::function<void(bool)> irq_cb;
    YM() : chip(*this) {}
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override { timer_left[tnum & 1] = duration < 0 ? -1 : duration; }
    void ymfm_update_irq(bool asserted) override { irq = asserted; if (irq_cb) irq_cb(asserted); }
    void advance(int clocks)
    {
        for (int t = 0; t < 2; ++t) {
            if (timer_left[t] < 0) continue;
            timer_left[t] -= clocks;
            if (timer_left[t] <= 0) { timer_left[t] = -1; m_engine->engine_timer_expired(uint32_t(t)); }
        }
    }
};

S32Sound::S32Sound()
{
    ym_[0] = std::make_unique<YM>();
    ym_[1] = std::make_unique<YM>();
    ym_[0]->irq_cb = [this](bool on) { if (on) signal_irq(0); else clear_irq(0); }; // SOUND_IRQ_YM3438
}

S32Sound::~S32Sound() = default;

void S32Sound::attach(const std::vector<uint8_t>* rom) { rom_ = rom; }

void S32Sound::init_z80()
{
    z80_init(&z_);
    z_.read_byte = &S32Sound::rd;
    z_.write_byte = &S32Sound::wr;
    z_.port_in = &S32Sound::in;
    z_.port_out = &S32Sound::out;
    z_.userdata = this;
}

void S32Sound::reset()
{
    init_z80();
    std::memset(shared_, 0, sizeof shared_);
    std::memset(irq_control_, 0, sizeof irq_control_);
    irq_input_ = 0;
    irq_line_ = false;
    irq_vector_ = 0;
    dummy_ = 0;
    bank_ = 0;
    in_reset_ = true;
    budget_ = 0;
    ym_acc_ = 0;
    pcm_acc_ = 0;
    pcm_l_ = pcm_r_ = pcm_pl_ = pcm_pr_ = 0;
    for (auto& y : ym_) { y->chip.reset(); y->timer_left[0] = y->timer_left[1] = -1; y->irq = false; }
    pcm_.reset();
    out_.clear();
}

void S32Sound::set_reset_line(bool asserted)
{
    if (!asserted && in_reset_) init_z80();
    in_reset_ = asserted;
}

// MAME update_sound_irq_state
void S32Sound::update_irq()
{
    const uint8_t effirq = irq_input_ & ~irq_control_[3] & 0x07;
    irq_line_ = false;
    for (int vector = 0; vector < 3; vector++)
        if ((effirq >> vector) & 1) { irq_line_ = true; irq_vector_ = uint8_t(2 * vector); break; }
}

void S32Sound::signal_irq(int which)
{
    for (int i = 0; i < 3; i++)
        if (irq_control_[i] == which) irq_input_ |= uint8_t(1 << i);
    update_irq();
}

void S32Sound::clear_irq(int which)
{
    for (int i = 0; i < 3; i++)
        if (irq_control_[i] == which) irq_input_ &= uint8_t(~(1 << i));
    update_irq();
}

uint8_t S32Sound::rd(void* u, uint16_t a)
{
    auto& s = *static_cast<S32Sound*>(u);
    if (a < 0xa000) return s.rom_ && a < s.rom_->size() ? (*s.rom_)[a] : 0xff;
    if (a < 0xc000) {
        const size_t o = size_t(s.bank_) * 0x2000 + (a - 0xa000);
        return s.rom_ && !s.rom_->empty() ? (*s.rom_)[o % s.rom_->size()] : 0xff;
    }
    if (a < 0xd000) return 0xff;                       // RF5C68 registers (write only)
    if (a < 0xe000) return s.pcm_.mem_r(a & 0xfff);
    return s.shared_[a & 0x1fff];
}

void S32Sound::wr(void* u, uint16_t a, uint8_t v)
{
    auto& s = *static_cast<S32Sound*>(u);
    if (a < 0xc000) return;
    if (a < 0xd000) { if ((a & 0xf) <= 8) s.pcm_.reg_w(a & 0xf, v); return; }
    if (a < 0xe000) { s.pcm_.mem_w(a & 0xfff, v); return; }
    s.shared_[a & 0x1fff] = v;
}

uint8_t S32Sound::in(z80* z, uint8_t port)
{
    auto& s = *static_cast<S32Sound*>(z->userdata);
    if ((port & 0xf0) == 0x80) return s.ym_[0]->chip.read(port & 3);
    if ((port & 0xf0) == 0x90) return s.ym_[1]->chip.read(port & 3);
    if (port == 0xf1) return s.dummy_;
    return 0xff;
}

void S32Sound::out(z80* z, uint8_t port, uint8_t v)
{
    auto& s = *static_cast<S32Sound*>(z->userdata);
    switch (port & 0xf0) {
        case 0x80: s.ym_[0]->chip.write(port & 3, v); return;
        case 0x90: s.ym_[1]->chip.write(port & 3, v); return;
        case 0xa0: s.bank_ = uint16_t((s.bank_ & ~0x3f) | (v & 0x3f)); return;
        case 0xb0: s.bank_ = uint16_t((s.bank_ & 0x3f) | ((v & 0x04) << 4) | ((v & 0x03) << 7)); return;
        case 0xc0: {
            const int off = port & 0xf;
            if (off & 1) { s.irq_input_ &= v; s.update_irq(); }
            if (off & 4) { if (s.on_v60_irq) s.on_v60_irq(); }
            return;
        }
        case 0xd0: s.irq_control_[port & 3] = v; s.update_irq(); return;
        default: break;
    }
    if (port == 0xf1) s.dummy_ = v;
}

void S32Sound::advance(int cycles)
{
    // YM3438: one sample per 144 clocks; the Z80 runs on the same clock
    ym_acc_ += cycles;
    // RF5C68 at 12.5 MHz / 384
    pcm_acc_ += int64_t(cycles) * 12500000;
    const int64_t pcm_period = int64_t(384) * CLOCK;
    while (pcm_acc_ >= pcm_period) {
        pcm_acc_ -= pcm_period;
        pcm_pl_ = pcm_l_;
        pcm_pr_ = pcm_r_;
        pcm_.sample(pcm_l_, pcm_r_);
    }
    while (ym_acc_ >= 144) {
        ym_acc_ -= 144;
        ym_[0]->advance(144);
        ym_[1]->advance(144);
        if (!audio_) continue;
        ymfm::ym3438::output_data o1, o2;
        ym_[0]->chip.generate(&o1, 1);
        ym_[1]->chip.generate(&o2, 1);
        const float f = float(pcm_acc_) / float(pcm_period);
        const float pl = float(pcm_pl_) + float(pcm_l_ - pcm_pl_) * f;
        const float pr = float(pcm_pr_) + float(pcm_r_ - pcm_pr_) * f;
        // MAME: each YM3438 at 0.30, the RF5C68 at 0.40 per side
        // (x1.8 overall: the board is quiet next to the other games)
        const float l = (float(o1.data[0] + o2.data[0]) * 0.30f + pl * 0.40f) * 1.8f;
        const float r = (float(o1.data[1] + o2.data[1]) * 0.30f + pr * 0.40f) * 1.8f;
        out_.push_back(int16_t(std::clamp(l, -32768.0f, 32767.0f)));
        out_.push_back(int16_t(std::clamp(r, -32768.0f, 32767.0f)));
    }
}

void S32Sound::run(int cycles)
{
    budget_ += cycles;
    if (in_reset_ || !rom_) { advance(budget_); budget_ = 0; return; }
    int done = 0;
    while (done < budget_) {
        // level-triggered IRQ with the vector on the data bus (IM 2)
        z_.int_pending = irq_line_;
        z_.int_data = irq_vector_;
        const unsigned long before = z_.cyc;
        z80_step(&z_);
        const int d = int(z_.cyc - before);
        advance(d);
        done += d;
    }
    budget_ -= done;
}

void S32Sound::take_samples(std::vector<int16_t>& out)
{
    out.insert(out.end(), out_.begin(), out_.end());
    out_.clear();
}

std::vector<uint8_t> S32Sound::save() const
{
    StateWriter w;
    w.put(z_);
    w.bytes(shared_, sizeof shared_);
    w.bytes(irq_control_, sizeof irq_control_);
    w.put(irq_input_); w.put(irq_line_); w.put(irq_vector_); w.put(dummy_); w.put(bank_);
    w.put(in_reset_); w.put(budget_); w.put(ym_acc_); w.put(pcm_acc_);
    w.put(pcm_l_); w.put(pcm_r_); w.put(pcm_pl_); w.put(pcm_pr_);
    pcm_.save(w);
    for (const auto& y : ym_) {
        w.put(y->timer_left); w.put(y->irq);
        std::vector<uint8_t> d;
        ymfm::ymfm_saved_state ss(d, true);
        y->chip.save_restore(ss);
        w.blob(d);
    }
    return w.data;
}

bool S32Sound::load(const std::vector<uint8_t>& v)
{
    StateReader r(v);
    z80 z;
    r.get(z);
    r.bytes(shared_, sizeof shared_);
    r.bytes(irq_control_, sizeof irq_control_);
    r.get(irq_input_); r.get(irq_line_); r.get(irq_vector_); r.get(dummy_); r.get(bank_);
    r.get(in_reset_); r.get(budget_); r.get(ym_acc_); r.get(pcm_acc_);
    r.get(pcm_l_); r.get(pcm_r_); r.get(pcm_pl_); r.get(pcm_pr_);
    pcm_.load(r);
    std::vector<uint8_t> d[2];
    for (int i = 0; i < 2; ++i) { r.get(ym_[i]->timer_left); r.get(ym_[i]->irq); r.blob(d[i]); }
    if (!r.ok) return false;
    z.read_byte = &S32Sound::rd;
    z.write_byte = &S32Sound::wr;
    z.port_in = &S32Sound::in;
    z.port_out = &S32Sound::out;
    z.userdata = this;
    z_ = z;
    for (int i = 0; i < 2; ++i) {
        ymfm::ymfm_saved_state ss(d[i], false);
        ym_[i]->chip.save_restore(ss);
    }
    return true;
}

} // namespace vp::sega
