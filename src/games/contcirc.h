// Pseudo Scaler 86 - Continental Circus (Taito, 1987) on emulated Taito Z hardware.
//
// Hybrid, like Chase H.Q.: the two original 68000 programs run on Musashi
// cores, the sound board on the Z80 + YM2610 module, and the Taito Z video
// chips are drawn natively per eye. Differences from Chase H.Q. (MAME
// taito_z.c): 16x8 sprite parts (128 per sprite), a palette with red and
// blue swapped, both CPUs on IRQ 6, CPU B always running, steering through
// I/O ports 8/9 of CPU B, and a narrower visible area (224 lines).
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

class ContCirc : public Game {
public:
    ContCirc();
    ~ContCirc() override;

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
    Feedback feedback() const override
    {
        Feedback f = fb_;
        f.speed_kmh = float(shared_.r16(0x5b4)); // km/h as shown on the HUD
        f.top_kmh = 360.0f;
        return f;
    }
    std::vector<RamRegion> debug_ram() const override
    {
        return {{"A", 0x080000, ram_a_.b.data(), ram_a_.size(), true}, {"shared", 0x084000, shared_.b.data(), shared_.size(), true}};
    }
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;

    // DIP switch B (default 0xdf: 3D alternate frames off)
    uint8_t dsw_b = 0xdf;

    // debugging
    uint16_t out_port() const { return out_; }
    uint32_t pc_a() const { return cpu_a_->pc(); }
    uint32_t pc_b() const { return cpu_b_->pc(); }
    uint32_t sound_commands() const { return syt_.commands_seen; }

    struct BusA;
    struct BusB;

private:
    void apply_inputs(const Inputs& in);
    void out_w(uint16_t v);
    void draw_sprites(Canvas& c, const stereo::Eye& eye) const;
    float road_inv_for_row(int g) const;

    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> rom_a_, rom_b_, road_rom_, spritemap_;
    GfxSet gfx_scr_, gfx_obj_;

    taitoz::Mem16 ram_a_{0x4000}, shared_{0x4000}, ram_b_{0x4000}, spriteram_{0x700};
    taitoz::TC0100SCN scn_;
    taitoz::TC0150ROD rod_;
    taitoz::TC0110PCR pcr_;
    taitoz::TaitoIOC ioc_;
    taitoz::TC0140SYT syt_;
    taitoz::TaitoSound sound_;
    uint16_t out_ = 0;          // 0x090000: road palette bank, sound reset, 3D glasses
    int16_t steer_ = 0;

    std::unique_ptr<BusA> bus_a_;
    std::unique_ptr<BusB> bus_b_;
    std::unique_ptr<M68000> cpu_a_, cpu_b_;

    taitoz::RoadParams road_params_;
    stereo::RoadDepth road_depth_;
    Canvas canvas_[2];
    Feedback fb_;
};

} // namespace vp
