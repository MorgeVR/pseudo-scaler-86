// Pseudo Scaler 86 - Hot Chase sound board: 6809E + three K007232, after
// MAME's wecleman driver (BSD-3).
//
// 6809 map: 0000-07ff RAM, 1000 / 2000 / 3000 K007232 #1-#3 (even and odd
// registers swapped), 4000-4007 volume and sample banks, 6000 latch from the
// main CPU, 7000 acknowledge (sets the handshake bit the main CPU polls),
// 8000-ffff ROM. FIRQ at 496 Hz; the main CPU sends IRQs and can hold the
// board in reset.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "core/m6809.h"
#include "core/state.h"
#include "machines/konami/wec_sound.h"

namespace vp::konami {

class HotChaseSound : public Bus6809 {
public:
    static constexpr int CLOCK = 3579545;          // K007232s; the 6809E runs at half
    static constexpr int CPU_CLOCK = CLOCK / 2;

    HotChaseSound();
    void attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* s1, const std::vector<uint8_t>* s2,
                const std::vector<uint8_t>* s3);
    void reset();
    void run(int cpu_cycles);
    int sample_rate() const { return CLOCK / 128; }
    void take_samples(std::vector<int16_t>& out);

    void latch_w(uint8_t v) { latch_ = v; }
    void irq() { hs_ = false; cpu_.irq_hold(); }
    bool handshake() const { return hs_; }
    void set_reset_line(bool asserted);

    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

    uint8_t read(uint16_t a) override;
    void write(uint16_t a, uint8_t v) override;

private:
    void advance(int cpu_cycles);

    M6809 cpu_{*this};
    const std::vector<uint8_t>* prog_ = nullptr;
    K007232 pcm_[3];
    uint8_t ram_[0x800] = {};
    uint8_t latch_ = 0;
    bool hs_ = false;
    bool in_reset_ = false;
    int budget_ = 0;
    int firq_acc_ = 0;           // cycles towards the next 496 Hz FIRQ
    int pcm_acc_ = 0;            // cycles towards the next PCM sample (64 CPU cycles)
    std::vector<int16_t> out_;
};

} // namespace vp::konami
