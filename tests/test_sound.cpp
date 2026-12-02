// Pseudo Scaler 86 - sound board regression test.
// A tiny Z80 program programs YM2610 FM channel 1 as a pure sine at 440 Hz;
// the test runs the real TaitoSound board and measures the output pitch.
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <vector>

#include "machines/taitoz/chips.h"
#include "machines/taitoz/taito_sound.h"

using namespace vp::taitoz;

int main()
{
    std::vector<uint8_t> prog(0x1c000, 0);
    size_t pc = 0;
    auto emit = [&](std::initializer_list<uint8_t> b) { for (auto x : b) prog[pc++] = x; };
    auto ym = [&](uint8_t reg, uint8_t val) {
        emit({0x3e, reg, 0x32, 0x00, 0xe0});  // LD A,reg ; LD (E000),A
        emit({0x3e, val, 0x32, 0x01, 0xe0});  // LD A,val ; LD (E001),A
    };
    // channel 1 (port A): operator 4 alone, sine, full level, fast attack, sustain
    ym(0x41, 0x7f); ym(0x45, 0x7f); ym(0x49, 0x7f); // other operators silent
    ym(0x3d, 0x01);                                 // op4 DT=0 MUL=1
    ym(0x4d, 0x00);                                 // op4 TL=0
    ym(0x5d, 0x1f);                                 // op4 AR=31
    ym(0x6d, 0x00); ym(0x7d, 0x00); ym(0x8d, 0x0f); // no decay, SL=0, RR=15
    ym(0xb1, 0x07);                                 // algorithm 7, no feedback
    ym(0xb5, 0xc0);                                 // left + right
    // 440 Hz: fnum = 440 * 2^(21-block) / (8 MHz / 144), block 4 -> 1038
    ym(0xa5, (4 << 3) | (1038 >> 8));
    ym(0xa1, 1038 & 0xff);
    ym(0x28, 0xf1);                                 // key on, all operators, channel 1
    emit({0x18, 0xfe});                             // JR $

    TC0140SYT syt;
    TaitoSound snd;
    std::vector<uint8_t> empty;
    snd.attach(&prog, &empty, &empty, &syt);
    snd.reset();
    for (int i = 0; i < 60; ++i) snd.run(TaitoSound::Z80_CLOCK / 60); // one second
    std::vector<int16_t> out;
    snd.take_samples(out);

    const int rate = snd.sample_rate();
    const size_t frames = out.size() / 2;
    // measure frequency from zero crossings over the last 0.5 s
    size_t start = frames - size_t(rate / 2), zc = 0;
    double peak = 0;
    for (size_t i = start + 1; i < frames; ++i) {
        const int a = out[(i - 1) * 2], b = out[i * 2];
        if ((a < 0) != (b < 0)) ++zc;
        peak = std::max(peak, std::fabs(double(b)));
    }
    const double hz = zc / 2.0 / 0.5;
    const double cents = 1200.0 * std::log2(hz / 440.0);
    std::printf("sample rate %d Hz, %zu samples in 1 s, tone %.1f Hz (%+.1f cents), peak %.0f\n",
                rate, frames, hz, cents, peak);
    const bool ok = frames > size_t(rate * 0.99) && frames < size_t(rate * 1.01) && std::fabs(cents) < 10 && peak > 1000;
    std::printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
