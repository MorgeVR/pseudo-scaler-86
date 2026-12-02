#include <vector>
#include <memory>
#include <cstdint>
#include "machines/taitoz/taito_sound.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/state.h"
#include "ymfm_opn.h"

namespace vp::taitoz {

// Nothing is mapped in the Z80's I/O space on this board: reads return 0xff.
static uint8_t port_rd(z80*, uint8_t) { return 0xff; }
static void port_wr(z80*, uint8_t, uint8_t) {}

struct TaitoSound::YM : ymfm::ymfm_interface {
    TaitoSound& s;
    ymfm::ym2610 chip;
    const std::vector<uint8_t>* adpcm_a = nullptr;
    const std::vector<uint8_t>* adpcm_b = nullptr;
    int64_t timer_left[2] = {-1, -1}; // YM clocks until expiry, -1 = stopped
    bool irq = false;

    explicit YM(TaitoSound& owner) : s(owner), chip(*this)
    {
        // one output sample per 144 input clocks (FM rate); ymfm defaults to
        // clock/16, which would make every FM note 9x too slow
        chip.set_fidelity(ymfm::OPN_FIDELITY_MED);
    }

    void ymfm_set_timer(uint32_t tnum, int32_t duration) override { timer_left[tnum & 1] = duration < 0 ? -1 : duration; }
    void ymfm_update_irq(bool asserted) override { if (asserted && !irq) ++s.counters.irq_rises; irq = asserted; }
    uint8_t ymfm_external_read(ymfm::access_class type, uint32_t address) override
    {
        const std::vector<uint8_t>* r = (type == ymfm::ACCESS_ADPCM_A) ? adpcm_a
                                      : (type == ymfm::ACCESS_ADPCM_B) ? adpcm_b : nullptr;
        if (!r || r->empty()) return 0;
        return (*r)[address % r->size()];
    }
    void timer_expired(int t) { ++s.counters.timer_fires; m_engine->engine_timer_expired(uint32_t(t)); }
};

TaitoSound::TaitoSound() : ym_(std::make_unique<YM>(*this)) {}
TaitoSound::~TaitoSound() = default;

void TaitoSound::attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* adpcm_a,
                        const std::vector<uint8_t>* adpcm_b, TC0140SYT* syt)
{
    prog_ = program;
    ym_->adpcm_a = adpcm_a;
    ym_->adpcm_b = adpcm_b;
    syt_ = syt;
    syt_->stub = false;
    syt_->slave_nmi = [this] { nmi(); };
    syt_->slave_reset = [this](bool a) { set_reset_line(a); };
}

void TaitoSound::reset()
{
    z80_init(&z_);
    z_.read_byte = &TaitoSound::rd;
    z_.write_byte = &TaitoSound::wr;
    z_.port_in = &port_rd;
    z_.port_out = &port_wr;
    z_.userdata = this;
    std::memset(ram_, 0, sizeof ram_);
    bank_ = 0;
    in_reset_ = false;
    budget_ = 0;
    for (auto& p : pan_) p = 1.0f;
    ym_->chip.reset();
    ym_->chip.set_fidelity(ymfm::OPN_FIDELITY_MED);
    ym_->timer_left[0] = ym_->timer_left[1] = -1;
    ym_->irq = false;
    ym_clock_frac_ = 0;
    out_.clear();
}

void TaitoSound::set_reset_line(bool asserted)
{
    if (asserted && !in_reset_) {
        // hold: registers reset when the line is released
    } else if (!asserted && in_reset_) {
        z80_init(&z_);
        z_.read_byte = &TaitoSound::rd;
        z_.write_byte = &TaitoSound::wr;
        z_.port_in = &port_rd;
        z_.port_out = &port_wr;
        z_.userdata = this;
    }
    in_reset_ = asserted;
}

uint8_t TaitoSound::rd(void* u, uint16_t a)
{
    auto& s = *static_cast<TaitoSound*>(u);
    if (a < 0x4000) return (*s.prog_)[a];
    if (a < 0x8000) {
        const size_t off = 0xc000 + size_t(s.bank_) * 0x4000 + (a - 0x4000);
        return off < s.prog_->size() ? (*s.prog_)[off] : 0;
    }
    if (a >= 0xc000 && a < 0xe000) return s.ram_[a - 0xc000];
    if (a >= 0xe000 && a <= 0xe003) return s.ym_->chip.read(a & 3);
    if (a == 0xe201) { ++s.counters.comm_reads; return s.syt_->slave_comm_r(); }
    return 0;
}

void TaitoSound::wr(void* u, uint16_t a, uint8_t v)
{
    auto& s = *static_cast<TaitoSound*>(u);
    if (a >= 0xc000 && a < 0xe000) { s.ram_[a - 0xc000] = v; return; }
    if (a >= 0xe000 && a <= 0xe003) { ++s.counters.ym_writes; static const bool trace = std::getenv("VP_TRACE_YM") != nullptr; if (trace) std::fprintf(stderr, "ym w %x %02x\n", a & 3, v); s.ym_->chip.write(a & 3, v); return; }
    if (a == 0xe200) { s.syt_->slave_port_w(v); return; }
    if (a == 0xe201) { s.syt_->slave_comm_w(v); return; }
    if (a >= 0xe400 && a <= 0xe403) { s.pan_[a & 3] = v / 255.0f; return; }
    if (a == 0xf200) {
        const int banks = s.prog_ ? int((s.prog_->size() - 0xc000) / 0x4000) : 1;
        s.bank_ = (v & 7) % std::max(banks, 1);
        return;
    }
}

void TaitoSound::advance_ym(int clocks)
{
    while (clocks > 0) {
        int step = clocks;
        for (int t = 0; t < 2; ++t)
            if (ym_->timer_left[t] >= 0 && ym_->timer_left[t] < step) step = int(std::max<int64_t>(ym_->timer_left[t], 1));
        const int to_sample = int(144 - ym_clock_frac_);
        if (to_sample < step) step = to_sample;

        for (int t = 0; t < 2; ++t) {
            if (ym_->timer_left[t] < 0) continue;
            ym_->timer_left[t] -= step;
            if (ym_->timer_left[t] <= 0) {
                ym_->timer_left[t] = -1;
                ym_->timer_expired(t); // the engine re-arms the timer
            }
        }
        ym_clock_frac_ += step;
        if (ym_clock_frac_ >= 144) {
            ym_clock_frac_ -= 144;
            ymfm::ym2610::output_data o;
            ym_->chip.generate(&o, 1);
            // MAME routing: FM+ADPCM left/right through front/rear volumes,
            // SSG to the subwoofer at 0.2. Front and rear are summed here.
            float l = o.data[0] * (pan_[0] + pan_[1]) * 0.5f * fm_gain;
            float r = o.data[1] * (pan_[2] + pan_[3]) * 0.5f * fm_gain;
            if (mono) l = r = (l + r) * 0.5f;
            l += o.data[2] * 0.2f;
            r += o.data[2] * 0.2f;
            out_.push_back(int16_t(std::clamp(l, -32768.0f, 32767.0f)));
            out_.push_back(int16_t(std::clamp(r, -32768.0f, 32767.0f)));
        }
        clocks -= step;
    }
}

void TaitoSound::run(int cycles)
{
    if (in_reset_ || !prog_) {
        advance_ym(cycles * (YM_CLOCK / Z80_CLOCK));
        total_cycles_ += uint64_t(cycles);
        return;
    }
    // Carry the last instruction's overshoot into the next call, so the
    // Z80 and YM2610 run at exactly their clock however finely the frame is
    // sliced (otherwise sound runs fast by about one instruction per slice).
    budget_ += cycles;
    int done = 0;
    while (done < budget_) {
        // the YM2610 IRQ is a level-triggered line on INT
        if (ym_->irq) z80_gen_int(&z_, 0xff);
        else z_.int_pending = false;
        const unsigned long before = z_.cyc;
        z80_step(&z_);
        const int d = int(z_.cyc - before);
        advance_ym(d * (YM_CLOCK / Z80_CLOCK));
        done += d;
    }
    budget_ -= done;
    total_cycles_ += uint64_t(done);
}

int64_t TaitoSound::debug_timer(int t) const { return ym_->timer_left[t & 1]; }
bool TaitoSound::debug_irq() const { return ym_->irq; }

void TaitoSound::take_samples(std::vector<int16_t>& out)
{
    out.insert(out.end(), out_.begin(), out_.end());
    out_.clear();
}

// ---------------------------------------------------------------------------
// save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> TaitoSound::save() const
{
    StateWriter w;
    w.put(z_);                       // function pointers are re-attached on load
    w.bytes(ram_, sizeof ram_);
    w.put(bank_);
    w.put(in_reset_);
    w.put(pan_);
    w.put(ym_clock_frac_);
    w.put(ym_->timer_left);
    w.put(ym_->irq);
    std::vector<uint8_t> ymdata;
    ymfm::ymfm_saved_state ss(ymdata, true);
    ym_->chip.save_restore(ss);
    w.blob(ymdata);
    w.put(budget_);
    return w.data;
}

bool TaitoSound::load(const std::vector<uint8_t>& v)
{
    StateReader r(v);
    z80 z;
    r.get(z);
    uint8_t ram[sizeof ram_];
    r.bytes(ram, sizeof ram);
    int bank = 0;
    bool in_reset = false;
    float pan[4];
    int64_t frac = 0, timers[2];
    bool irq = false;
    r.get(bank); r.get(in_reset); r.get(pan); r.get(frac); r.get(timers); r.get(irq);
    std::vector<uint8_t> ymdata;
    r.blob(ymdata);
    if (!r.ok) return false;
    int budget = 0;
    if (r.pos + sizeof budget <= r.data.size()) r.get(budget); // older states lack it
    budget_ = budget;

    z.read_byte = &TaitoSound::rd;
    z.write_byte = &TaitoSound::wr;
    z.port_in = &port_rd;
    z.port_out = &port_wr;
    z.userdata = this;
    z_ = z;
    std::memcpy(ram_, ram, sizeof ram_);
    bank_ = bank;
    in_reset_ = in_reset;
    std::memcpy(pan_, pan, sizeof pan_);
    ym_clock_frac_ = frac;
    ym_->timer_left[0] = timers[0];
    ym_->timer_left[1] = timers[1];
    ym_->irq = irq;
    ymfm::ymfm_saved_state ss(ymdata, false);
    ym_->chip.save_restore(ss);
    ym_->chip.invalidate_caches(); // derived operator caches are not part of the saved state
    out_.clear();
    return true;
}

} // namespace vp::taitoz
