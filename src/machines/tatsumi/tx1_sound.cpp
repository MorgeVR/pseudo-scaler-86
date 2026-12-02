#include <vector>
#include <memory>
#include <cstdint>
#include "machines/tatsumi/tx1_sound.h"

#include <algorithm>
#include <cstring>

#include "ymfm_misc.h"

namespace vp::tatsumi {

namespace {
constexpr int PIT_CLOCK = TX1Sound::PIXEL_CLOCK / 16;  // 375 kHz
constexpr int IRQ_PERIOD = 8192;                        // Z80 clocks (6 MHz / 4 / 2048 / 2)
constexpr int FRAC = 30;

struct Tables {
    double w0[4], w1[3], w2[3];
    double gains[16];
    Tables()
    {
        // engine resistor networks, normalised so a full network gives 10000
        const double r0[4] = {390e3, 180e3, 180e3, 180e3}, r1[3] = {180e3, 390e3, 56e3}, r2[3] = {390e3, 390e3, 180e3};
        auto norm = [](const double* r, int n, double* w) {
            double s = 0;
            for (int i = 0; i < n; ++i) s += 1.0 / r[i];
            for (int i = 0; i < n; ++i) w[i] = 10000.0 * (1.0 / r[i]) / s;
        };
        norm(r0, 4, w0); norm(r1, 3, w1); norm(r2, 3, w2);
        // opponent engine gain: 4 switched resistors (180K/56K/22K/shunt) into a 100K / 180K stage
        const double shunt = 250.0, R = 100000.0 + shunt, RI = 180000.0;
        const double sw[4] = {180000.0 + shunt, 56000.0 + shunt, 22000.0 + shunt, shunt};
        for (int i = 0; i < 16; ++i) {
            double g = 1.0 / R;
            for (int b = 0; b < 4; ++b) if (i & (1 << b)) g += 1.0 / sw[b];
            gains[i] = -(1.0 / g) / RI;
        }
    }
};
const Tables& tab() { static const Tables t; return t; }

void update_engine(int eng[4])
{
    const int p0 = eng[0], p1 = eng[1], p2 = eng[2], p3 = eng[3];
    eng[0] = !p0;
    if (p0 && !eng[0]) eng[1] = !p1;
    eng[2] = !(p2 && !p3);
    eng[3] = !p2;
}
} // namespace

struct TX1Sound::AY : ymfm::ymfm_interface {
    TX1Sound& s;
    ymfm::ym2149 chip;
    explicit AY(TX1Sound& o) : s(o), chip(*this) {}
    void ymfm_external_write(ymfm::access_class type, uint32_t address, uint8_t data) override
    {
        if (type != ymfm::ACCESS_IO) return;
        if (address == 0) s.ay_out_a_ = uint8_t(~data);  // all outputs inverted
        else {
            s.ay_out_b_ = uint8_t(data ^ 0x0f);         // only B3-0 inverted
            s.ay_gain_ = ((s.ay_out_b_ >> 4) & 1) ? 1.5f : 2.0f;
        }
    }
};

TX1Sound::TX1Sound() : ay_(std::make_unique<AY>(*this)) {}
TX1Sound::~TX1Sound() = default;

void TX1Sound::hook_z80()
{
    z_.read_byte = &TX1Sound::rd;
    z_.write_byte = &TX1Sound::wr;
    z_.port_in = &TX1Sound::port_rd;
    z_.port_out = &TX1Sound::port_wr;
    z_.userdata = this;
}

void TX1Sound::reset()
{
    z80_init(&z_);
    hook_z80();
    std::memset(ram_, 0, sizeof ram_);
    halted_ = false;
    latch_a_ = latch_b_ = 0;
    for (int i = 0; i < 3; ++i) { pit_count_[i] = 0; pit_idx_[i] = 0; step_[i] = 0; pit_out_[i] = 0; for (int& e : eng_[i]) e = 0; }
    ay_->chip.reset();
    ay_out_a_ = ay_out_b_ = 0;
    ay_gain_ = 2.0f;
    ay_div_ = 0; ay_last_ = 0;
    irq_acc_ = smp_acc_ = 0;
    dc_ = dc_in_ = 0;
    out_.clear();
}

void TX1Sound::pit_w(int offset, uint8_t v)
{
    if (offset < 3) {
        if (pit_idx_[offset] == 0) { pit_count_[offset] = uint16_t((pit_count_[offset] & 0xff00) | v); pit_idx_[offset] = 1; }
        else { pit_count_[offset] = uint16_t((pit_count_[offset] & 0x00ff) | (v << 8)); pit_idx_[offset] = 0; }
    } else if (((v >> 1) & 7) == 3) {
        const int c = (v >> 6) & 3;
        if (c < 3) { pit_idx_[c] = 0; pit_count_[c] = 0; }
    }
}

uint8_t TX1Sound::rd(void* u, uint16_t a)
{
    auto& s = *static_cast<TX1Sound*>(u);
    if (a < 0x2000) return a < s.prog_->size() ? (*s.prog_)[a] : 0xff;
    if (a >= 0x3000 && a < 0x4000) return s.ram_[a & 0x7ff];
    if (a >= 0xb000 && a < 0xc000) return s.ram_[a & 0x7ff];
    if (a >= 0x5000 && a < 0x5004) {
        switch (a & 3) {
        case 0: return s.latch_a_;
        case 1: return uint8_t(s.in.ppi_d | s.latch_b_);
        case 2: return s.in.ppi_c;
        default: return 0xff;
        }
    }
    return 0xff;
}

void TX1Sound::wr(void* u, uint16_t a, uint8_t v)
{
    auto& s = *static_cast<TX1Sound*>(u);
    if (a >= 0x3000 && a < 0x4000) { s.ram_[a & 0x7ff] = v; return; }
    if (a >= 0xb000 && a < 0xc000) { s.ram_[a & 0x7ff] = v; return; }
    if (a == 0x4000) { z80_gen_int(&s.z_, 0xff); return; }
    if (a >= 0x6000 && a < 0x6004) { s.pit_w(a & 3, v); return; }
    if (a >= 0x7000 && a < 0x8000) { // latch the pedals and the wheel
        s.latch_a_ = uint8_t(((s.in.brake & 0xf) << 4) | (s.in.accel & 0xf));
        s.latch_b_ = uint8_t(s.in.steer & 0xf);
        return;
    }
}

uint8_t TX1Sound::port_rd(z80* z, uint8_t port)
{
    auto& s = *static_cast<TX1Sound*>(z->userdata);
    if (port == 0x40) return s.ay_->chip.read_data();
    return 0xff;
}

void TX1Sound::port_wr(z80* z, uint8_t port, uint8_t v)
{
    auto& s = *static_cast<TX1Sound*>(z->userdata);
    // MAME ay8910_data_address_w: 0x40 data, 0x41 address latch
    if (port == 0x41) s.ay_->chip.write_address(v);
    else if (port == 0x40) s.ay_->chip.write_data(v);
}

uint8_t TX1Sound::space_r(uint16_t a) { return rd(this, a); }
void TX1Sound::space_w(uint16_t a, uint8_t v) { wr(this, a, v); }

void TX1Sound::sample()
{
    const Tables& t = tab();
    const double f2s = double(1u << FRAC) / double(OUT_RATE);
    for (int c = 0; c < 3; ++c) {
        const uint32_t st = pit_count_[c] ? uint32_t(double(PIT_CLOCK / pit_count_[c]) * f2s) : 0;
        if (step_[c] & (1u << FRAC)) {
            update_engine(eng_[c]);
            if (c == 0) pit_out_[0] = t.w0[0] * eng_[0][0] + t.w0[1] * eng_[0][1] + t.w0[2] * eng_[0][2] + t.w0[3] * eng_[0][3];
            else {
                const double* w = c == 1 ? t.w1 : t.w2;
                pit_out_[c] = w[0] * eng_[c][0] + w[1] * eng_[c][1] + w[2] * eng_[c][3];
            }
            step_[c] &= (1u << FRAC) - 1;
        }
        step_[c] += st;
    }
    const double gain2 = t.gains[ay_out_b_ & 0xf];
    const double gain3 = ((ay_out_b_ >> 5) & 1) ? 1.0 : 1.5;
    const double eng = (pit_out_[0] + pit_out_[1]) * gain3 + 2.0 * pit_out_[2] * gain2;

    if (ay_div_ == 0) {
        ymfm::ym2149::output_data o;
        ay_->chip.generate(&o, 1);
        ay_last_ = double(o.data[0] + o.data[1] + o.data[2]);
    }
    ay_div_ = (ay_div_ + 1) & 3;

    const double m = 0.2 * eng + 0.1 * ay_gain_ * ay_last_;
    const float y = float(m) - dc_in_ + 0.997f * dc_;
    dc_in_ = float(m);
    dc_ = y;
    const int16_t v = int16_t(std::clamp(y * 3.0f, -32768.0f, 32767.0f));
    out_.push_back(v);
    out_.push_back(v);
}

void TX1Sound::run(int cycles)
{
    // carry the overshoot of the last instruction into the next call, so the
    // Z80 (and the sample clock tied to it) runs at exactly its rated speed
    budget_ += cycles;
    while (budget_ > 0) {
        int d;
        if (halted_ || !prog_) d = int(std::min<int64_t>(budget_, 64));
        else {
            const unsigned long before = z_.cyc;
            z80_step(&z_);
            d = int(z_.cyc - before);
            if (d <= 0) d = 4;
        }
        budget_ -= d;
        irq_acc_ += d;
        if (irq_acc_ >= IRQ_PERIOD) { irq_acc_ -= IRQ_PERIOD; z80_gen_int(&z_, 0xff); }
        smp_acc_ += d;
        while (smp_acc_ >= 64) { smp_acc_ -= 64; sample(); }
    }
}

void TX1Sound::take_samples(std::vector<int16_t>& out)
{
    out.insert(out.end(), out_.begin(), out_.end());
    out_.clear();
}

std::vector<uint8_t> TX1Sound::save() const
{
    StateWriter w;
    w.tag("TX1SND-2");
    w.put(budget_);
    w.put(z_);
    w.bytes(ram_, sizeof ram_);
    w.put(halted_); w.put(latch_a_); w.put(latch_b_);
    w.put(pit_count_); w.put(pit_idx_);
    w.put(ay_out_a_); w.put(ay_out_b_); w.put(ay_gain_);
    w.put(step_); w.put(eng_); w.put(pit_out_); w.put(ay_div_); w.put(ay_last_);
    w.put(irq_acc_); w.put(smp_acc_);
    std::vector<uint8_t> d;
    ymfm::ymfm_saved_state ss(d, true);
    ay_->chip.save_restore(ss);
    w.blob(d);
    return w.data;
}

bool TX1Sound::load(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("TX1SND-2");
    int64_t budget = 0;
    r.get(budget);
    z80 z;
    r.get(z);
    uint8_t ram[sizeof ram_];
    r.bytes(ram, sizeof ram);
    bool h; uint8_t la, lb, oa, ob; float g;
    uint16_t pc[3]; int pi[3]; uint32_t st[3]; int eng[3][4]; double po[3]; int ad; double al; int64_t ia, sa;
    r.get(h); r.get(la); r.get(lb); r.get(pc); r.get(pi); r.get(oa); r.get(ob); r.get(g);
    r.get(st); r.get(eng); r.get(po); r.get(ad); r.get(al); r.get(ia); r.get(sa);
    std::vector<uint8_t> d;
    r.blob(d);
    if (!r.ok) return false;
    z_ = z; hook_z80();
    std::memcpy(ram_, ram, sizeof ram_);
    halted_ = h; latch_a_ = la; latch_b_ = lb;
    std::memcpy(pit_count_, pc, sizeof pc); std::memcpy(pit_idx_, pi, sizeof pi);
    ay_out_a_ = oa; ay_out_b_ = ob; ay_gain_ = g;
    std::memcpy(step_, st, sizeof st); std::memcpy(eng_, eng, sizeof eng); std::memcpy(pit_out_, po, sizeof po);
    ay_div_ = ad; ay_last_ = al; irq_acc_ = ia; smp_acc_ = sa;
    ymfm::ymfm_saved_state ss(d, false);
    ay_->chip.save_restore(ss);
    budget_ = budget;
    out_.clear();
    return true;
}

} // namespace vp::tatsumi
