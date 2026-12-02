#include <vector>
#include <memory>
#include <cstdint>
#include "machines/topspeed/topspeed_sound.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/state.h"
#include "ymfm_opm.h"

namespace vp::topspeed {

// Nothing is mapped in the Z80's I/O space on this board: reads return 0xff.
static uint8_t port_rd(z80*, uint8_t) { return 0xff; }
static void port_wr(z80*, uint8_t, uint8_t) {}

// ---------------------------------------------------------------------------
// MSM5205 (OKI ADPCM; tables as in MAME msm5205.c)
// ---------------------------------------------------------------------------
namespace {
struct AdpcmTables {
    int diff[49 * 16];
    AdpcmTables()
    {
        static const int nbl2bit[16][4] = {
            {1, 0, 0, 0},  {1, 0, 0, 1},  {1, 0, 1, 0},  {1, 0, 1, 1},  {1, 1, 0, 0},  {1, 1, 0, 1},
            {1, 1, 1, 0},  {1, 1, 1, 1},  {-1, 0, 0, 0}, {-1, 0, 0, 1}, {-1, 0, 1, 0}, {-1, 0, 1, 1},
            {-1, 1, 0, 0}, {-1, 1, 0, 1}, {-1, 1, 1, 0}, {-1, 1, 1, 1}};
        for (int step = 0; step <= 48; ++step) {
            const int stepval = int(std::floor(16.0 * std::pow(11.0 / 10.0, double(step))));
            for (int nib = 0; nib < 16; ++nib)
                diff[step * 16 + nib] = nbl2bit[nib][0] * (stepval * nbl2bit[nib][1] + stepval / 2 * nbl2bit[nib][2] +
                                                           stepval / 4 * nbl2bit[nib][3] + stepval / 8);
        }
    }
};
const AdpcmTables& tables() { static const AdpcmTables t; return t; }
const int index_shift[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
} // namespace

void MSM5205::clock()
{
    if (reset_) { signal_ = 0; step_ = 0; return; }
    signal_ += tables().diff[step_ * 16 + (data_ & 15)];
    signal_ = std::clamp(signal_, -2048, 2047);
    step_ = std::clamp(step_ + index_shift[data_ & 7], 0, 48);
}

// ---------------------------------------------------------------------------
// YM2151 glue
// ---------------------------------------------------------------------------
struct TopSpeedSound::YM : ymfm::ymfm_interface {
    TopSpeedSound& s;
    ymfm::ym2151 chip;
    int64_t timer_left[2] = {-1, -1};
    bool irq = false;
    explicit YM(TopSpeedSound& owner) : s(owner), chip(*this) {}
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override { timer_left[tnum & 1] = duration < 0 ? -1 : duration; }
    void ymfm_update_irq(bool asserted) override { irq = asserted; }
    void ymfm_external_write(ymfm::access_class type, uint32_t, uint8_t data) override
    {
        // CT1/CT2 output pins select the Z80 ROM bank (MAME sound_bankswitch_w)
        if (type == ymfm::ACCESS_IO) s.bank_ = data & 3;
    }
    void timer_expired(int t) { m_engine->engine_timer_expired(uint32_t(t)); }
};

TopSpeedSound::TopSpeedSound() : ym_(std::make_unique<YM>(*this)) {}
TopSpeedSound::~TopSpeedSound() = default;

void TopSpeedSound::attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* adpcm, taitoz::TC0140SYT* syt)
{
    prog_ = program;
    adpcm_ = adpcm;
    syt_ = syt;
    syt_->stub = false;
    syt_->slave_nmi = [this] { nmi(); };
    syt_->slave_reset = [this](bool a) { set_reset_line(a); };
}

void TopSpeedSound::reset()
{
    budget_ = 0;
    z80_init(&z_);
    z_.read_byte = &TopSpeedSound::rd;
    z_.write_byte = &TopSpeedSound::wr;
    z_.port_in = &port_rd;
    z_.port_out = &port_wr;
    z_.userdata = this;
    std::memset(ram_, 0, sizeof ram_);
    bank_ = 0;
    in_reset_ = false;
    ym_->chip.reset();
    ym_->timer_left[0] = ym_->timer_left[1] = -1;
    ym_->irq = false;
    ym_frac_ = msm_frac_ = 0;
    msm_.reset();
    adpcm_pos_ = 0;
    adpcm_data_ = -1;
    out_.clear();
}

void TopSpeedSound::set_reset_line(bool asserted)
{
    if (!asserted && in_reset_) {
        z80_init(&z_);
        z_.read_byte = &TopSpeedSound::rd;
        z_.write_byte = &TopSpeedSound::wr;
        z_.port_in = &port_rd;
        z_.port_out = &port_wr;
        z_.userdata = this;
    }
    in_reset_ = asserted;
}

uint8_t TopSpeedSound::rd(void* u, uint16_t a)
{
    auto& s = *static_cast<TopSpeedSound*>(u);
    if (a < 0x4000) return (*s.prog_)[a];
    if (a < 0x8000) {
        const size_t off = 0xc000 + size_t(s.bank_) * 0x4000 + (a - 0x4000);
        return off < s.prog_->size() ? (*s.prog_)[off] : 0;
    }
    if (a < 0x9000) return s.ram_[a - 0x8000];
    if (a == 0x9000 || a == 0x9001) return s.ym_->chip.read(a & 1);
    if (a == 0xa001) return s.syt_->slave_comm_r();
    return 0;
}

void TopSpeedSound::wr(void* u, uint16_t a, uint8_t v)
{
    auto& s = *static_cast<TopSpeedSound*>(u);
    if (a >= 0x8000 && a < 0x9000) { s.ram_[a - 0x8000] = v; return; }
    if (a == 0x9000 || a == 0x9001) { s.ym_->chip.write(a & 1, v); return; }
    if (a == 0xa000) { s.syt_->slave_port_w(v); return; }
    if (a == 0xa001) { s.syt_->slave_comm_w(v); return; }
    if (a == 0xb000) { // sample start: address high byte, release the decoder
        s.adpcm_pos_ = (s.adpcm_pos_ & 0x00ff) | (v << 8);
        s.msm_.set_reset(false);
        return;
    }
    if (a == 0xb800) { // sample stop
        s.msm_.set_reset(true);
        s.adpcm_pos_ &= 0xff00;
        return;
    }
}

void TopSpeedSound::msm_vck()
{
    // MAME topspeed_msm5205_vck: two nibbles per byte, high first
    if (adpcm_data_ != -1) {
        msm_.data_w(uint8_t(adpcm_data_ & 0x0f));
        adpcm_data_ = -1;
    } else {
        adpcm_data_ = (adpcm_ && !adpcm_->empty()) ? (*adpcm_)[size_t(adpcm_pos_) % adpcm_->size()] : 0;
        adpcm_pos_ = (adpcm_pos_ + 1) & 0x1ffff;
        msm_.data_w(uint8_t(adpcm_data_ >> 4));
    }
    msm_.clock();
}

void TopSpeedSound::advance(int clocks)
{
    static constexpr int MSM_PERIOD = YM_CLOCK / MSM_RATE; // 500
    while (clocks > 0) {
        int step = clocks;
        for (int t = 0; t < 2; ++t)
            if (ym_->timer_left[t] >= 0 && ym_->timer_left[t] < step) step = int(std::max<int64_t>(ym_->timer_left[t], 1));
        step = std::min<int>(step, int(64 - ym_frac_));
        step = std::min<int>(step, int(MSM_PERIOD - msm_frac_));
        for (int t = 0; t < 2; ++t) {
            if (ym_->timer_left[t] < 0) continue;
            ym_->timer_left[t] -= step;
            if (ym_->timer_left[t] <= 0) { ym_->timer_left[t] = -1; ym_->timer_expired(t); }
        }
        msm_frac_ += step;
        if (msm_frac_ >= MSM_PERIOD) { msm_frac_ -= MSM_PERIOD; msm_vck(); }
        ym_frac_ += step;
        if (ym_frac_ >= 64) {
            ym_frac_ -= 64;
            ymfm::ym2151::output_data o;
            ym_->chip.generate(&o, 1);
            // MAME mix (YM 0.3 + 0.3, ADPCM 0.6) at 75 % so the loudest passages do not clip
            const float m = ((o.data[0] + o.data[1]) * 0.30f + float(msm_.output()) * 0.60f) * 0.75f;
            const int16_t v = int16_t(std::clamp(m, -32768.0f, 32767.0f));
            out_.push_back(v);
            out_.push_back(v);
        }
        clocks -= step;
    }
}

void TopSpeedSound::run(int cycles)
{
    if (in_reset_ || !prog_) { advance(cycles); return; }
    budget_ += cycles; // carry the overshoot of the last instruction (exact clock)
    int done = 0;
    while (done < budget_) {
        if (ym_->irq) z80_gen_int(&z_, 0xff);
        else z_.int_pending = false;
        const unsigned long before = z_.cyc;
        z80_step(&z_);
        const int d = int(z_.cyc - before);
        advance(d); // Z80 and YM2151 share the 4 MHz clock
        done += d;
    }
    budget_ -= done;
}

void TopSpeedSound::take_samples(std::vector<int16_t>& out)
{
    out.insert(out.end(), out_.begin(), out_.end());
    out_.clear();
}

std::vector<uint8_t> TopSpeedSound::save() const
{
    StateWriter w;
    w.put(z_);
    w.bytes(ram_, sizeof ram_);
    w.put(bank_);
    w.put(in_reset_);
    w.put(ym_frac_);
    w.put(msm_frac_);
    w.put(ym_->timer_left);
    w.put(ym_->irq);
    msm_.save(w);
    w.put(adpcm_pos_);
    w.put(adpcm_data_);
    std::vector<uint8_t> ymdata;
    ymfm::ymfm_saved_state ss(ymdata, true);
    ym_->chip.save_restore(ss);
    w.blob(ymdata);
    w.put(budget_);
    return w.data;
}

bool TopSpeedSound::load(const std::vector<uint8_t>& v)
{
    StateReader r(v);
    z80 z;
    r.get(z);
    uint8_t ram[sizeof ram_];
    r.bytes(ram, sizeof ram);
    int bank = 0;
    bool in_reset = false, irq = false;
    int64_t yf = 0, mf = 0, timers[2];
    r.get(bank); r.get(in_reset); r.get(yf); r.get(mf); r.get(timers); r.get(irq);
    MSM5205 msm;
    msm.load(r);
    int pos = 0, data = -1;
    r.get(pos); r.get(data);
    std::vector<uint8_t> ymdata;
    r.blob(ymdata);
    if (!r.ok) return false;
    int budget = 0;
    if (r.pos + sizeof budget <= r.data.size()) r.get(budget); // older states lack it
    budget_ = budget;
    z.read_byte = &TopSpeedSound::rd;
    z.write_byte = &TopSpeedSound::wr;
    z.port_in = &port_rd;
    z.port_out = &port_wr;
    z.userdata = this;
    z_ = z;
    std::memcpy(ram_, ram, sizeof ram_);
    bank_ = bank; in_reset_ = in_reset; ym_frac_ = yf; msm_frac_ = mf;
    ym_->timer_left[0] = timers[0]; ym_->timer_left[1] = timers[1]; ym_->irq = irq;
    msm_ = msm; adpcm_pos_ = pos; adpcm_data_ = data;
    ymfm::ymfm_saved_state ss(ymdata, false);
    ym_->chip.save_restore(ss);
    ym_->chip.invalidate_caches();
    out_.clear();
    return true;
}

} // namespace vp::topspeed
