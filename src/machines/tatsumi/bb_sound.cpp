#include <vector>
#include <memory>
#include <cstdint>
#include "machines/tatsumi/bb_sound.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstdio>
#include <cstdlib>

#include "ymfm_misc.h"

namespace vp::tatsumi {

namespace {
inline uint8_t reverse8(uint8_t v)
{
    v = uint8_t(((v & 0xf0) >> 4) | ((v & 0x0f) << 4));
    v = uint8_t(((v & 0xcc) >> 2) | ((v & 0x33) << 2));
    v = uint8_t(((v & 0xaa) >> 1) | ((v & 0x55) << 1));
    return v;
}
inline int bit(int v, int b) { return (v >> b) & 1; }

constexpr int PIT_CLOCK = BBSound::ZCLK / 8;        // 937.5 kHz
constexpr int NOISE_STEPS = (PIT_CLOCK / 4) / 29297; // noise clocks per output sample (8)
constexpr int IRQ_PERIOD = BBSound::Z80_CLOCK / (BBSound::ZCLK / 2 / 4 / 2048); // 8192 Z80 clocks

// Engine DAC: four outputs of a counter chain through 330K/220K/330K/220K
// into a summing node, normalised to 0..16384.
struct EngineTables {
    uint16_t volt[16];
    double gains[16];
    EngineTables()
    {
        const double r[4] = {330e3, 220e3, 330e3, 220e3};
        double sum = 0;
        for (double x : r) sum += 1.0 / x;
        double w[4];
        for (int i = 0; i < 4; ++i) w[i] = 16384.0 * (1.0 / r[i]) / sum;
        static const int seq[16] = {0x0, 0x1, 0xe, 0xf, 0x8, 0x9, 0x6, 0x7, 0xc, 0xd, 0xe, 0xf, 0x4, 0x5, 0x6, 0x7};
        for (int i = 0; i < 16; ++i)
            volt[i] = uint16_t(w[0] * bit(seq[i], 0) + w[1] * bit(seq[i], 1) + w[2] * bit(seq[i], 2) + w[3] * bit(seq[i], 3) + 0.5);
        // opponent engine stereo fade: 4-bit attenuator (47K/22K/10K/5K6,
        // each shorted by a 250R switch) into a 100K inverting stage
        const double R[4] = {47000.0, 22000.0, 10000.0, 5600.0};
        const double shunt = 250.0;
        for (int i = 0; i < 16; ++i) {
            double tot = 0;
            for (int b = 0; b < 4; ++b) {
                const bool on = (i >> (3 - b)) & 1; // index bit 3 switches R1
                tot += on ? 1.0 / (1.0 / R[b] + 1.0 / shunt) : R[b];
            }
            gains[i] = -1.0 / (1.0 / tot + 1.0 / 100e3) / 100e3;
        }
    }
};
const EngineTables& eng() { static const EngineTables t; return t; }
} // namespace

struct BBSound::YM : ymfm::ymfm_interface {
    BBSound& s;
    int which;
    ymfm::ym2149 chip;
    YM(BBSound& owner, int n) : s(owner), which(n), chip(*this) {}
    void ymfm_external_write(ymfm::access_class type, uint32_t address, uint8_t data) override
    {
        if (type != ymfm::ACCESS_IO) return;
        if (which == 0) {
            if (address == 0) s.ym1_out_a_ = uint8_t(data ^ 0xff);
        } else {
            if (address == 0) s.ym2_out_a_ = uint8_t(data ^ 0xff);
            else {
                s.ym2_out_b_ = uint8_t(data ^ 0xff);
                // rear speakers are folded into the front pair: double gain when off
                s.ym_gain_[0] = (data & 0x80) ? 1.0f : 2.0f;
                s.ym_gain_[1] = (data & 0x40) ? 1.0f : 2.0f;
            }
        }
    }
    uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override
    {
        if (type != ymfm::ACCESS_IO || which != 0) return 0xff;
        return address == 0 ? s.in.ym1_a : s.in.ym1_b;
    }
};

BBSound::BBSound(bool junior) : junior_(junior)
{
    ym_[0] = std::make_unique<YM>(*this, 0);
    ym_[1] = std::make_unique<YM>(*this, 1);
}

BBSound::~BBSound() = default;

void BBSound::hook_z80()
{
    z_.read_byte = &BBSound::rd;
    z_.write_byte = &BBSound::wr;
    z_.port_in = &BBSound::port_rd;
    z_.port_out = &BBSound::port_wr;
    z_.userdata = this;
}

void BBSound::reset()
{
    z80_init(&z_);
    hook_z80();
    std::memset(ram_, 0, sizeof ram_);
    halted_ = false;
    for (auto& y : ym_) y->chip.reset();
    for (int i = 0; i < 3; ++i) { pit_count_[i] = 0; pit_idx_[i] = 0; }
    ym1_out_a_ = ym2_out_a_ = ym2_out_b_ = 0;
    ym_gain_[0] = ym_gain_[1] = 2.0f;
    step0_ = step1_ = 0;
    nlfsr_a_ = 0; nlfsr_b_ = 1; nlfsr_c_ = 0; nlfsr_d_ = 0; ncount_ = 0;
    irq_acc_ = smp_acc_ = 0;
    dc_[0] = dc_[1] = dc_in_[0] = dc_in_[1] = 0;
    out_.clear();
}

void BBSound::pit_w(int offset, uint8_t v)
{
    if (offset < 3) {
        if (pit_idx_[offset] == 0) { pit_count_[offset] = uint16_t((pit_count_[offset] & 0xff00) | v); pit_idx_[offset] = 1; }
        else { pit_count_[offset] = uint16_t((pit_count_[offset] & 0x00ff) | (v << 8)); pit_idx_[offset] = 0; }
    } else if (((v >> 1) & 7) == 3) { // mode 3 (square wave) is the only one used
        const int c = (v >> 6) & 3;
        if (c < 3) { pit_idx_[c] = 0; pit_count_[c] = 0; }
    }
}

uint8_t BBSound::rd(void* u, uint16_t a)
{
    auto& s = *static_cast<BBSound*>(u);
    if (a < 0x4000) return a < s.prog_->size() ? (*s.prog_)[a] : 0xff;
    if (a < 0x4800) return s.ram_[a & 0x7ff];
    if (a >= 0xc000 && a < 0xc800) return s.ram_[a & 0x7ff];
    if (!s.junior_) {
        if (a == 0x6000) return reverse8(uint8_t((s.in.accel & 0xf) << 4 | (s.in.steer & 0xf)));
        if (a == 0x6001) return reverse8(uint8_t((s.in.brake & 0xf) << 4));
        if (a >= 0x6800 && a < 0x6804) {
            switch (a & 3) {
            case 0: return s.in.ppi_a;
            case 2: return s.in.ppi_c;
            default: return 0xff;
            }
        }
    } else {
        if (a == 0x6000) return uint8_t((s.in.accel & 0xf) << 4 | (s.in.steer & 0xf));
        if (a == 0x6001) return uint8_t((s.in.brake & 0xf) << 4);
    }
    return 0xff;
}

void BBSound::wr(void* u, uint16_t a, uint8_t v)
{
    auto& s = *static_cast<BBSound*>(u);
    if (a >= 0x4000 && a < 0x4800) { s.ram_[a & 0x7ff] = v; return; }
    if (a >= 0xc000 && a < 0xc800) { s.ram_[a & 0x7ff] = v; return; }
    if (!s.junior_) {
        if (a >= 0x7000 && a < 0x7004) { s.pit_w(a & 3, v); return; }
        if (a == 0x7800) { z80_gen_int(&s.z_, 0xff); return; }
        // 6800-6803 PPI: port B drives the coin counters, nothing audible
    } else {
        if (a >= 0x5000 && a < 0x5004) { s.pit_w(a & 3, v); return; }
        if (a == 0x7000) { z80_gen_int(&s.z_, 0xff); return; }
    }
}

uint8_t BBSound::port_rd(z80* z, uint8_t port)
{
    auto& s = *static_cast<BBSound*>(z->userdata);
    if (port == 0x40) return s.ym_[0]->chip.read_data();
    if (port == 0x80) return s.ym_[1]->chip.read_data();
    return 0xff;
}

void BBSound::port_wr(z80* z, uint8_t port, uint8_t v)
{
    auto& s = *static_cast<BBSound*>(z->userdata);
    const int chip = port == 0x40 || port == 0x41 ? 0 : (port == 0x80 || port == 0x81 ? 1 : -1);
    if (chip < 0) return;
    // MAME ay8910_data_address_w: even port = data, odd port = address latch
    if (port & 1) s.ym_[chip]->chip.write_address(v);
    else s.ym_[chip]->chip.write_data(v);
}

uint8_t BBSound::space_r(uint16_t a) { return rd(this, a); }
void BBSound::space_w(uint16_t a, uint8_t v) { wr(this, a, v); }

void BBSound::sample()
{
    const EngineTables& t = eng();
    // 8253 channels 0 and 1: player's and opponents' engines
    const double f2s = double(1 << 24) / 29297.0;
    const uint32_t st0 = pit_count_[0] ? uint32_t((PIT_CLOCK / pit_count_[0]) * f2s) : 0;
    const uint32_t st1 = pit_count_[1] ? uint32_t((PIT_CLOCK / pit_count_[1]) * f2s) : 0;
    const double gain0 = junior_ ? (bit(ym2_out_b_, 3) ? 1.0 : 2.0) : (bit(ym1_out_a_, 3) ? 1.0 : 2.0);
    const int n1_en = bit(ym2_out_b_, 4), n2_en = bit(ym2_out_b_, 5);
    const double g1l = t.gains[ym2_out_a_ >> 4] * 5.0, g1r = t.gains[ym2_out_a_ & 0xf] * 5.0;
    const double pit0 = t.volt[(step0_ >> 24) & 0xf], pit1 = t.volt[(step1_ >> 24) & 0xf];

    // tyre screech: CD4006 shift register clocking a 4040 counter
    for (int i = 0; i < NOISE_STEPS; ++i) {
        const int p13 = bit(nlfsr_a_, 3), p12 = bit(nlfsr_b_, 4), p10 = bit(nlfsr_c_, 3), p8 = bit(nlfsr_d_, 3);
        nlfsr_a_ = p12 | ((nlfsr_a_ << 1) & 0xf);
        nlfsr_b_ = (p8 ^ p12) | ((nlfsr_b_ << 1) & 0x1f);
        nlfsr_c_ = p13 | ((nlfsr_c_ << 1) & 0xf);
        nlfsr_d_ = p10 | ((nlfsr_d_ << 1) & 0x1f);
        if (!bit(nlfsr_c_, 3) && p10) ncount_ = (ncount_ + 1) & 0x0fff;
    }
    double n1 = 8192, n2 = 8192;
    if (n1_en) { n1 = (!bit(ncount_, 6)) * 16000; if (bit(ncount_, 10)) n1 /= 2; }
    if (n2_en) { n2 = (!bit(ncount_, 5)) * 16000; if (bit(ncount_, 10)) n2 /= 2; }

    const double bl = n1 + n2 + pit0 * gain0 + pit1 * g1l;
    const double br = n1 + n2 + pit0 * gain0 + pit1 * g1r;
    step0_ += st0;
    step1_ += st1;

    ymfm::ym2149::output_data o[2];
    ym_[0]->chip.generate(&o[0], 1);
    ym_[1]->chip.generate(&o[1], 1);
    const double y0 = double(o[0].data[0] + o[0].data[1] + o[0].data[2]);
    const double y1 = double(o[1].data[0] + o[1].data[1] + o[1].data[2]);
    double l = 0.20 * bl + 0.15 * ym_gain_[0] * y0;
    double r = 0.20 * br + 0.15 * ym_gain_[1] * y1;
    // the analogue stages are AC coupled: remove the DC the engine DACs and
    // idle noise outputs sit at
    const double in[2] = {l, r};
    for (int c = 0; c < 2; ++c) {
        const float y = float(in[c]) - dc_in_[c] + 0.995f * dc_[c];
        dc_in_[c] = float(in[c]);
        dc_[c] = y;
    }
    out_.push_back(int16_t(std::clamp(dc_[0] * 2.0f, -32768.0f, 32767.0f)));
    out_.push_back(int16_t(std::clamp(dc_[1] * 2.0f, -32768.0f, 32767.0f)));
}

void BBSound::run(int cycles)
{
    // carry the overshoot of the last instruction into the next call, so the
    // Z80 (and the sample clock tied to it) runs at exactly its rated speed
    budget_ += cycles;
    while (budget_ > 0) {
        int d;
        if (halted_ || !prog_) {
            d = int(std::min<int64_t>(budget_, 64));
        } else {
            const unsigned long before = z_.cyc;
            z80_step(&z_);
            d = int(z_.cyc - before);
            if (d <= 0) d = 4;
        }
        budget_ -= d;
        irq_acc_ += d;
        if (irq_acc_ >= IRQ_PERIOD) { irq_acc_ -= IRQ_PERIOD; z80_gen_int(&z_, 0xff); }
        smp_acc_ += d;
        while (smp_acc_ >= 128) { smp_acc_ -= 128; sample(); } // 2 Z80 clocks per YM clock, 64 YM clocks per sample
    }
}

void BBSound::take_samples(std::vector<int16_t>& out)
{
    out.insert(out.end(), out_.begin(), out_.end());
    out_.clear();
}

std::vector<uint8_t> BBSound::save() const
{
    StateWriter w;
    w.tag("BBSND-2");
    w.put(budget_);
    w.put(z_);
    w.bytes(ram_, sizeof ram_);
    w.put(halted_);
    w.put(pit_count_); w.put(pit_idx_);
    w.put(ym1_out_a_); w.put(ym2_out_a_); w.put(ym2_out_b_); w.put(ym_gain_);
    w.put(step0_); w.put(step1_);
    w.put(nlfsr_a_); w.put(nlfsr_b_); w.put(nlfsr_c_); w.put(nlfsr_d_); w.put(ncount_);
    w.put(irq_acc_); w.put(smp_acc_);
    for (const auto& y : ym_) {
        std::vector<uint8_t> d;
        ymfm::ymfm_saved_state ss(d, true);
        y->chip.save_restore(ss);
        w.blob(d);
    }
    return w.data;
}

bool BBSound::load(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("BBSND-2");
    int64_t budget = 0;
    r.get(budget);
    z80 z;
    r.get(z);
    uint8_t ram[sizeof ram_];
    r.bytes(ram, sizeof ram);
    bool h = false;
    r.get(h);
    uint16_t pc[3]; int pi[3];
    r.get(pc); r.get(pi);
    uint8_t a1, a2, b2; float g[2];
    r.get(a1); r.get(a2); r.get(b2); r.get(g);
    uint32_t s0, s1;
    r.get(s0); r.get(s1);
    int na, nb, nc, nd, cnt;
    r.get(na); r.get(nb); r.get(nc); r.get(nd); r.get(cnt);
    int64_t ia, sa;
    r.get(ia); r.get(sa);
    std::vector<uint8_t> yd[2];
    r.blob(yd[0]); r.blob(yd[1]);
    if (!r.ok) return false;
    z_ = z;
    hook_z80();
    std::memcpy(ram_, ram, sizeof ram_);
    halted_ = h;
    std::memcpy(pit_count_, pc, sizeof pc); std::memcpy(pit_idx_, pi, sizeof pi);
    ym1_out_a_ = a1; ym2_out_a_ = a2; ym2_out_b_ = b2; ym_gain_[0] = g[0]; ym_gain_[1] = g[1];
    step0_ = s0; step1_ = s1;
    nlfsr_a_ = na; nlfsr_b_ = nb; nlfsr_c_ = nc; nlfsr_d_ = nd; ncount_ = cnt;
    irq_acc_ = ia; smp_acc_ = sa;
    for (int i = 0; i < 2; ++i) {
        ymfm::ymfm_saved_state ss(yd[i], false);
        ym_[i]->chip.save_restore(ss);
    }
    budget_ = budget;
    out_.clear();
    return true;
}

} // namespace vp::tatsumi
