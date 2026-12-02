// Pseudo Scaler 86 - Top Speed / Full Throttle (Taito, 1987).
//
// The forerunner of the Taito Z board (MAME topspeed.c): two 68000s sharing
// 64 KB of RAM, a Z80 sound board with a YM2151 and an MSM5205, two PC080SN
// tilemap chips (four 512x512 layers, two of which draw the road, recoloured
// per line from a raster table), and 16x8-part zoom sprites assembled through
// a sprite map held in RAM. Full Throttle is the Japanese version; its zip
// needs the parent set (topspeed.zip) next to it for the shared ROMs.
#pragma once
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "core/gfx.h"
#include "core/m68000.h"
#include "core/rom.h"
#include "game.h"
#include "machines/taitoz/chips.h"
#include "machines/topspeed/pc080sn.h"
#include "machines/topspeed/topspeed_sound.h"
#include "video/canvas.h"

namespace vp {

class TopSpeed : public Game {
public:
    explicit TopSpeed(bool full_throttle = false);
    ~TopSpeed() override;

    const GameInfo& info() const override { return info_; }
    bool load(const std::string& rom_path, std::string& err) override;
    void reset() override;
    void run_frame(const Inputs& in) override;
    void begin_render(const stereo::Settings& s) override;
    void render(const RenderOptions& opt, Image& out) override;
    bool frame_is_flat() const override { return !road_active_; }
    std::string stereo_debug() const override;
    int  audio_sample_rate() const override { return sound_.sample_rate(); }
    void take_audio(std::vector<int16_t>& out) override { sound_.take_samples(out); }
    std::vector<uint8_t> save_state() const override;
    bool load_state(const std::vector<uint8_t>& data) override;
    Feedback feedback() const override;
    std::vector<RamRegion> debug_ram() const override
    {
        return {{"A", 0x800000, ram_a_.b.data(), ram_a_.size(), true}, {"shared", 0x400000, shared_.b.data(), shared_.size(), true}};
    }
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;

    struct BusA;
    struct BusB;

private:
    void apply_inputs(const Inputs& in);
    void cpua_ctrl_w(uint16_t v);
    void draw_sprites(Canvas& c, const stereo::Eye& eye) const;
    void analyse_road();
    int sprite_content_bottom(int index) const; // lowest drawn native row of a sprite, -1 if none

    bool fullthrl_;
    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> rom_a_, rom_b_;
    GfxSet gfx_scr_, gfx_obj_;

    taitoz::Mem16 shared_{0x10000}, ram_a_{0x10000}, palram_{0x4000}, spriteram_{0x1000}, spritemap_{0x10000};
    topspeed::PC080SN scn1_, scn2_;
    taitoz::TaitoIOC ioc_;
    taitoz::TC0140SYT syt_;
    topspeed::TopSpeedSound sound_;
    uint32_t pal_rgba_[0x2000] = {};
    uint16_t cpua_ctrl_ = 0xff;
    uint32_t rng_ = 0x2468ace1;

    std::unique_ptr<BusA> bus_a_;
    std::unique_ptr<BusB> bus_b_;
    std::unique_ptr<M68000> cpu_a_, cpu_b_;

    // depth (worked out per frame from the road layers)
    static constexpr int SCREEN_H = 240;
    float line_inv_[SCREEN_H] = {};
    float span_l_[SCREEN_H] = {}, span_r_[SCREEN_H] = {};
    Feedback fb_;
    bool road_active_ = false;
    int horizon_ = -1;
    float h0_ = -1.0f;   // vanishing line (smoothed)
    Canvas canvas_[2];
};

} // namespace vp
