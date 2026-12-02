// Pseudo Scaler 86 - Pole Position (Namco, 1982) and Pole Position II (1983).
//
// Hybrid like the other modules: the Z80 and the two Z8002s run the original
// programs, and so do the four Namco custom MCUs (51XX inputs / coins, 53XX
// steering and DIP switches, 52XX speech, 54XX noise) on a ported MB88xx
// core with their own firmware. Video (background, road, zoomed sprites,
// text) is drawn natively per eye. Follows MAME's polepos driver (BSD-3).
#pragma once
#include <cstdint>
#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "core/gfx.h"
#include "core/rom.h"
#include "game.h"
#include "machines/namco/polepos_sound.h"

extern "C" {
#include "z80.h"
}

class z8002_device;
class mb88_cpu_device;

namespace vp {

class PolePos : public Game {
public:
    explicit PolePos(bool pp2);
    ~PolePos() override;

    const GameInfo& info() const override { return info_; }
    bool load(const std::string& rom_path, std::string& err) override;
    void reset() override;
    void run_frame(const Inputs& in) override;
    void begin_render(const stereo::Settings& s) override;
    void render(const RenderOptions& opt, Image& out) override;
    bool frame_is_flat() const override { return !road_active_; }
    std::string stereo_debug() const override;
    int  audio_sample_rate() const override { return namco::PolePosSound::RATE; }
    void take_audio(std::vector<int16_t>& out) override { out.insert(out.end(), audio_.begin(), audio_.end()); audio_.clear(); }
    std::vector<uint8_t> save_state() const override;
    bool load_state(const std::vector<uint8_t>& data) override;
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;
    Feedback feedback() const override;
    std::vector<RamRegion> debug_ram() const override
    {
        return {{"z80", 0x8000, z80ram_.data(), z80ram_.size(), false},
                {"nv", 0x3000, nvram_.data(), nvram_.size(), false},
                {"spr16", 0x8000, reinterpret_cast<const uint8_t*>(sprite16_.data()), sprite16_.size() * 2, false}};
    }

    struct Z8kMem;
    struct Z8kIo;

    // bus handlers (public for the C callbacks)
    uint8_t z80_read(uint16_t a);
    void z80_write(uint16_t a, uint8_t v);
    uint8_t z80_in(uint8_t port);
    void z80_out(uint8_t port, uint8_t v);
    uint16_t z8k_read(int cpu, uint32_t a);
    void z8k_write(int cpu, uint32_t a, uint16_t v, uint16_t mask);

private:
    void latch_w(int bit, bool v);
    void ctrl06_w(uint8_t v);
    uint8_t data06_r();
    void data06_w(uint8_t v);
    void nmi06_tick();
    void set_nmi(bool state);
    void set_chipsel(int i, bool state);
    void apply_inputs(const Inputs& in);
    void run_slice(int z80_cycles);
    uint8_t steering_changed();
    void build_palette();
    float road_line_inv(int y) const;   // y = raw screen line 128..255
    void road_line(int y, uint16_t* line, int& xscroll) const;

    bool pp2_;
    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> z80rom_, sub1_, sub2_, road_rom_, scalelut_, proms_, wave_, engine_, rom52_;
    std::vector<uint8_t> fw51_, fw52_, fw53_, fw54_;
    GfxSet chars_, tiles_, spr_small_, spr_big_;

    // memory
    std::array<uint8_t, 0x800> nvram_{};
    std::array<uint8_t, 0x400> z80ram_{};
    std::array<uint16_t, 0x800> sprite16_{};
    std::array<uint16_t, 0x400> road16_{};
    std::array<uint16_t, 0x400> alpha16_{};
    std::array<uint16_t, 0x800> view16_{};
    uint16_t road_vscroll_ = 0, hscroll_ = 0;
    uint8_t latch_ = 0;               // LS259 outputs
    bool sub_irq_mask_ = false;
    bool sub_nvi_[2] = {};
    bool sub_reset_[2] = {true, true};
    bool z80_irq_ = false, z80_nmi_ = false;

    // 06XX
    uint8_t ctl06_ = 0;
    bool timer_state_ = false, read_stretch_ = false;
    int nmi_acc_ = 0, nmi_period_ = 0;
    bool timer_on_ = false;
    // custom chips
    uint8_t port51_ = 0, rw51_ = 0, port53_ = 0, cmd52_ = 0, cmd54_ = 0;
    uint16_t addr52_ = 0;
    int mcu_acc_ = 0;                  // MCU cycles x 12 owed
    // inputs
    uint8_t in0_ = 0xff, dswa_ = 0xff, dswb_ = 0xff;
    uint8_t accel_ = 0, brake_ = 0;
    uint8_t steer_now_ = 0, steer_last_ = 0, steer_delta_ = 0;
    int steer_accum_ = 0;
    bool auto_start_mask_ = true;
    float steer_pos_ = 0.0f;
    bool gear_ = false;
    // ADC
    uint8_t adc_result_ = 0;
    bool adc_intr_ = false;
    int adc_countdown_ = -1;
    // PP II protection
    int last_result_ = 0, last_signed_ = 0, last_unsigned_ = 0;

    int line_ = 0, line_cycles_ = 0;
    int audio_acc_ = 0;
    std::vector<int16_t> audio_;

    z80 z_{};
    int z80_budget_ = 0;
    std::unique_ptr<Z8kMem> mem1_, mem2_;
    std::unique_ptr<Z8kIo> io_;
    std::unique_ptr<z8002_device> sub_[2];
    int sub_budget_[2] = {};
    std::unique_ptr<mb88_cpu_device> mcu51_, mcu52_, mcu53_, mcu54_;
    namco::PolePosSound sound_;

    // palette (indirect colours from the PROMs)
    std::array<uint32_t, 128> colors_{};
    std::array<uint16_t, 0xf00> pen_ind_{};   // MAME pen -> colour index
    std::array<int, 256> vpos_mod_{};

    // render snapshot / depth
    float line_inv_[256] = {};
    bool road_active_ = false;
    Feedback fb_;
};

} // namespace vp
