#include <vector>
#include <cstdint>
#include "machines/konami/hotchase_sound.h"

#include <algorithm>
#include <cstring>

namespace vp::konami {

HotChaseSound::HotChaseSound() = default;

void HotChaseSound::attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* s1, const std::vector<uint8_t>* s2,
                           const std::vector<uint8_t>* s3)
{
    prog_ = program;
    pcm_[0].attach(s1);
    pcm_[1].attach(s2);
    pcm_[2].attach(s3);
}

void HotChaseSound::reset()
{
    std::memset(ram_, 0, sizeof ram_);
    latch_ = 0;
    hs_ = false;
    in_reset_ = false;
    budget_ = 0;
    firq_acc_ = pcm_acc_ = 0;
    for (auto& p : pcm_) { p.reset(); p.set_bank(0, 0); }
    out_.clear();
    cpu_.reset();
}

void HotChaseSound::set_reset_line(bool asserted)
{
    if (!asserted && in_reset_) cpu_.reset();
    in_reset_ = asserted;
}

uint8_t HotChaseSound::read(uint16_t a)
{
    if (a < 0x0800) return ram_[a];
    if (a >= 0x8000) return prog_ && a - 0x8000u < prog_->size() ? (*prog_)[a - 0x8000] : 0xff;
    const int chip = (a >> 12) - 1;
    if (chip >= 0 && chip < 3 && (a & 0xfff) <= 0x0d) { pcm_[chip].read((a & 0xf) ^ 1); return 0; }
    if (a == 0x6000) return latch_;
    return 0xff;
}

void HotChaseSound::write(uint16_t a, uint8_t v)
{
    if (a < 0x0800) { ram_[a] = v; return; }
    const int chip = (a >> 12) - 1;
    if (chip >= 0 && chip < 3 && (a & 0xfff) <= 0x0d) { pcm_[chip].write((a & 0xf) ^ 1, v); return; }
    if (a >= 0x4000 && a <= 0x4007) {
        const int o = a & 7;
        if (o < 6) {
            // volume: chip o / 2, channel o & 1; low nibble left, high nibble right
            pcm_[o >> 1].set_volume(o & 1, (v & 0x0f) * 0x08, (v >> 4) * 0x08);
        } else if (o == 6) {
            pcm_[0].set_bank((v >> 1) & 1, (v >> 3) & 1);
            pcm_[1].set_bank((v >> 2) & 1, (v >> 4) & 1);
        } else {
            pcm_[2].set_bank(v & 7, (v >> 3) & 7);
        }
        return;
    }
    if (a == 0x7000) { hs_ = true; return; }
}

void HotChaseSound::advance(int cycles)
{
    pcm_acc_ += cycles;
    while (pcm_acc_ >= 64) { // K007232 output rate: CLOCK / 128 = CPU clock / 64
        pcm_acc_ -= 64;
        int l = 0, r = 0;
        for (auto& p : pcm_) {
            int a, b;
            p.sample(a, b);
            l += a;
            r += b;
        }
        // MAME: each chip's outputs at 0.20 to left / right
        out_.push_back(int16_t(std::clamp(l * 0.35f, -32768.0f, 32767.0f)));
        out_.push_back(int16_t(std::clamp(r * 0.35f, -32768.0f, 32767.0f)));
    }
}

void HotChaseSound::run(int cycles)
{
    budget_ += cycles;
    if (in_reset_ || !prog_) { advance(budget_); budget_ = 0; return; }
    const int firq_period = CPU_CLOCK / 496;
    int done = 0;
    while (done < budget_) {
        const int c = cpu_.step();
        firq_acc_ += c;
        if (firq_acc_ >= firq_period) { firq_acc_ -= firq_period; cpu_.firq_hold(); }
        advance(c);
        done += c;
    }
    budget_ -= done;
}

void HotChaseSound::take_samples(std::vector<int16_t>& out)
{
    out.insert(out.end(), out_.begin(), out_.end());
    out_.clear();
}

std::vector<uint8_t> HotChaseSound::save() const
{
    StateWriter w;
    w.blob(cpu_.save());
    w.bytes(ram_, sizeof ram_);
    w.put(latch_); w.put(hs_); w.put(in_reset_); w.put(budget_); w.put(firq_acc_); w.put(pcm_acc_);
    for (const auto& p : pcm_) p.save(w);
    return w.data;
}

bool HotChaseSound::load(const std::vector<uint8_t>& v)
{
    StateReader r(v);
    std::vector<uint8_t> c;
    r.blob(c);
    r.bytes(ram_, sizeof ram_);
    r.get(latch_); r.get(hs_); r.get(in_reset_); r.get(budget_); r.get(firq_acc_); r.get(pcm_acc_);
    for (auto& p : pcm_) p.load(r);
    return r.ok && cpu_.load(c);
}

} // namespace vp::konami
