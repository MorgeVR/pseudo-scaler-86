// Pseudo Scaler 86 - more Taito Z games on one configurable module:
//
//   S.C.I. - Special Criminal Investigation (1989)  Chase H.Q.'s sequel
//   Enforce (1988)                                  Continental Circus video
//   Aqua Jack (1990)                                jet-ski / hovercraft shooter
//   Double Axle (1991)                              TC0480SCP backgrounds
//   Racing Beat (1991)                              TC0480SCP backgrounds
//
// Same hybrid approach as the other Taito Z modules: the two 68000 programs
// and the Z80 sound board are emulated; the video chips (TC0100SCN or
// TC0480SCP, TC0150ROD, sprite hardware) are drawn natively per eye.
// Memory maps, interrupts and sprite formats follow MAME's taito_z driver
// (BSD-3, David Graves and contributors).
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
#include "machines/taitoz/tc0480scp.h"
#include "machines/taitoz/taito_sound.h"
#include "video/canvas.h"

namespace vp {

enum class TZGame { SCI, Enforce, AquaJack, DblAxle, RacingB };

class TaitoZExt : public Game {
public:
    explicit TaitoZExt(TZGame g);
    ~TaitoZExt() override;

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
    Feedback feedback() const override;
    std::vector<RamRegion> debug_ram() const override
    {
        return {{"A", 0, ram_a_.b.data(), ram_a_.size(), true}, {"A2", 0x10000, ram_a2_.b.data(), ram_a2_.size(), true},
                {"shared", 0x20000, shared_.b.data(), shared_.size(), true}};
    }
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;

    // memory map devices
    enum class Dev : uint8_t {
        Rom, Mem, PalRam, Pcr, ScnCtrl, ScpCtrl, SprFrame, Ioc220, Ioc040, Nio, Steer, Sound, CpuCtrl, OutW, ReadFF,
    };
    struct MapEntry { uint32_t lo, hi; Dev dev; taitoz::Mem16* mem; };
    struct Bus68;

    // one decoded sprite
    struct Sprite {
        int x, y, zoomx, zoomy, tile, color, flipx, flipy, priority;
        int index;
    };

private:
    void setup_maps();
    void apply_inputs(const Inputs& in);
    void cpua_ctrl_w(uint16_t v);
    void out_w(uint8_t v);
    uint16_t steer_r(int offset) const;
    uint8_t ioc_read(int port) const;
    void pal_w(uint32_t off);
    void list_sprites(std::vector<Sprite>& v) const;
    void draw_sprites(Canvas& c, const stereo::Eye& eye) const;
    float road_inv_for_row(int g) const;
    void update_feel();

    TZGame g_;
    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> rom_a_, rom_b_, road_rom_, spritemap_;
    GfxSet gfx_scr_, gfx_obj_;

    // configuration
    int cpu_clock_ = 12000000;
    int slices_ = 256;        // CPU interleave per frame
    int screen_h_ = 240, first_row_ = 16;
    int spr_format_ = 0;      // 0 Continental Circus, 1 Battle Shark, 2 S.C.I. (two frames), 3 Aqua Jack
    int spr_y_offs_ = 0;
    int full_zoom_ = 0x3f;    // player's vehicle zoom (screen plane)
    float car_row_ = 245.0f;  // road graphics row at the player's contact line
    bool ground_rule_ = true;
    // Depth source: TC0150ROD rows (road graphics row = distance), a ground
    // plane fitted to the sprites (Aqua Jack's water is a flat tilemap), or
    // the TC0480SCP road layers' row zoom (Racing Beat).
    enum class DepthMode { Road, SpritePlane, ScpRowZoom } depth_mode_ = DepthMode::Road;
    float plane_h0_ = 124.0f;   // SpritePlane: horizon line (smoothed)
    float plane_den_ = 101.0f;  //   lines from horizon to the screen plane (inv 1)
    float scp_m_car_ = 2.5f;    // ScpRowZoom: road magnification at the player's car
    bool hud_full_zoom_ = false; // sprites at zoom 0x3f are HUD (panels, track map)
    int hud_rows_ = 0;           // sprites ending above this line are HUD (Racing Beat mirror)
    std::array<float, 256> line_inv_{};
    bool use_scp_ = false;
    bool int6_alternate_ = false;
    bool irq6_frame_ = false; // both CPUs on IRQ 6 instead of 4 (Enforce)

    taitoz::Mem16 ram_a_{0x10000}, ram_a2_{0x4000}, shared_{0x10000}, ram_b_{0x4000}, ram_b2_{0x4000};
    taitoz::Mem16 spriteram_{0x4000}, palram_{0x2000};
    std::array<uint32_t, 4096> pal_rgb_{};
    taitoz::TC0100SCN scn_;
    taitoz::TC0480SCP scp_;
    taitoz::TC0150ROD rod_;
    taitoz::TC0110PCR pcr_;
    taitoz::TaitoIOC ioc_;
    taitoz::TC0140SYT syt_;
    taitoz::TaitoSound sound_;
    uint16_t cpua_ctrl_ = 0xff;
    uint8_t out_ = 0;
    uint8_t spriteframe_ = 0;
    bool int6_toggle_ = false;
    int32_t int6_countdown_ = -1;
    int16_t steer_ = 0;
    int steer_span_ = 0x60;

    std::vector<MapEntry> map_a_, map_b_;
    std::unique_ptr<Bus68> bus_a_, bus_b_;
    std::unique_ptr<M68000> cpu_a_, cpu_b_;

    taitoz::RoadParams road_params_;
    stereo::RoadDepth road_depth_;
    Canvas canvas_[2];
    std::vector<Sprite> frame_sprites_;
    Feedback fb_;
    Canvas feel_canvas_;
};

} // namespace vp
