// Pseudo Scaler 86 - Night Striker (Taito, 1989) on emulated Taito Z hardware.
//
// Hybrid, like Chase H.Q., whose video hardware setup it shares (MAME
// taito_z.c uses Chase H.Q.'s screen update for it): 16x16 sprites from two
// object ROM sets, TC0100SCN, TC0150ROD with forks, TC0110PCR. Differences:
// a flight stick read through an A/D converter at 0xe40000 (each write starts
// a conversion that ends with IRQ 6 on CPU A), the I/O chip mapped as plain
// ports, and different memory maps.
#pragma once
#include <cstdint>
#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "core/gfx.h"
#include "core/m68000.h"
#include "core/rom.h"
#include "game.h"
#include "machines/taitoz/chips.h"
#include "machines/taitoz/tc0100scn.h"
#include "machines/taitoz/tc0150rod.h"
#include "machines/taitoz/taito_sound.h"
#include "video/canvas.h"

namespace vp {

class NightStr : public Game {
public:
    NightStr();
    ~NightStr() override;

    const GameInfo& info() const override { return info_; }
    bool load(const std::string& rom_path, std::string& err) override;
    void reset() override;
    void run_frame(const Inputs& in) override;
    void begin_render(const stereo::Settings& s) override;
    void render(const RenderOptions& opt, Image& out) override;
    bool frame_is_flat() const override { return !road_depth_.active(); }
    std::string stereo_debug() const override { return road_depth_.debug(); }
    int  audio_sample_rate() const override { return sound_.sample_rate(); }
    void take_audio(std::vector<int16_t>& out) override { sound_.take_samples(out); }
    std::vector<uint8_t> save_state() const override;
    bool load_state(const std::vector<uint8_t>& data) override;
    std::vector<RamRegion> debug_ram() const override
    {
        return {{"A", 0x100000, ram_a_.b.data(), ram_a_.size(), true}, {"shared", 0x110000, shared_.b.data(), shared_.size(), true}};
    }
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;

    struct BusA;
    struct BusB;

private:
    void apply_inputs(const Inputs& in);
    void cpua_ctrl_w(uint16_t v);
    void draw_sprites(Canvas& c, const stereo::Eye& eye) const;
    float road_inv_for_row(int g) const;

    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> rom_a_, rom_b_, road_rom_, spritemap_;
    GfxSet gfx_scr_, gfx_obja_, gfx_objb_;

    taitoz::Mem16 ram_a_{0x10000}, shared_{0x4000}, ram_b_{0x4000}, spriteram_{0x800};
    taitoz::TC0100SCN scn_;
    taitoz::TC0150ROD rod_;
    taitoz::TC0110PCR pcr_;
    taitoz::TaitoIOC ioc_;
    taitoz::TC0140SYT syt_;
    taitoz::TaitoSound sound_;
    uint16_t cpua_ctrl_ = 0xff;
    uint8_t stick_[4] = {0x80, 0x80, 0x80, 0x80}; // X, Y, X adjust, Y adjust
    int32_t adc_countdown_ = -1;                   // CPU A cycles until IRQ 6

    std::unique_ptr<BusA> bus_a_;
    std::unique_ptr<BusB> bus_b_;
    std::unique_ptr<M68000> cpu_a_, cpu_b_;

    taitoz::RoadParams road_params_;
    stereo::RoadDepth road_depth_;
    Canvas canvas_[2];
};

} // namespace vp
