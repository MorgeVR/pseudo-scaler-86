// Pseudo Scaler 86 - WEC Le Mans 24 (Konami, 1986).
//
// Hybrid like the Taito modules: the main and sub 68000s and the Z80 sound
// board run the original programs; the video hardware is drawn natively per
// eye. Hardware (MAME wecleman driver, Luca Elia, BSD-3):
//   main 68000: game logic, blitter (builds the sprite list), two 8x8 tile
//               layers made of 4 pages each with line scroll, a text layer,
//               a protection chip that blends colours (used for fades)
//   sub 68000:  writes the road: one road graphics row per screen line, or a
//               sky line; raised kerbs drawn a few lines above the road
//   sprites:    256 zoomed sprites from 4-bit graphics, z-sorted, with
//               shadows (pen 10 halves what is under it)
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
#include "machines/konami/wec_sound.h"
#include "machines/taitoz/chips.h"

namespace vp {

class WecLeMans : public Game {
public:
    WecLeMans();
    ~WecLeMans() override;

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
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;
    Feedback feedback() const override;
    std::vector<RamRegion> debug_ram() const override
    {
        return {{"A", 0x040000, ram_.b.data(), ram_.size(), true}, {"shared", 0x124000, shared_.b.data(), shared_.size(), true}};
    }

    struct BusMain;
    struct BusSub;
    struct Sprite {
        int x, y, total_w, total_h, tile_w, tile_h;
        uint32_t gfx;          // first pixel in the unpacked sprite graphics
        int pal;               // palette base (x16)
        bool flipx, flipy, shadow;
        int key;               // z-order key (drawn ascending)
        int index;
    };

private:
    void irqctrl_w(uint8_t v);
    void blit();
    uint16_t main_read16(uint32_t a);
    void main_write16(uint32_t a, uint16_t v);
    void apply_inputs(const Inputs& in);
    void list_sprites(std::vector<Sprite>& out) const;
    void update_cloud();
    float road_row_inv(int row) const;

    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> rom_a_, rom_b_, snd_rom_, samples_;
    std::vector<uint8_t> spr_;                 // unpacked: one 4-bit pixel per byte
    GfxSet tiles_, road_;

    taitoz::Mem16 ram_{0x4000}, shared_{0x4000}, page_{0x4000}, txt_{0x1000}, pal_{0x1000}, spriteram_{0x1000}, road_ram_{0x1000};
    uint16_t blit_regs_[9] = {};
    uint16_t prot_[3] = {};
    bool prot_state_ = false;
    uint8_t irqctrl_ = 0, selected_ip_ = 0, latch_ = 0, vibration_ = 0;
    uint8_t adc_result_ = 0;
    bool adc_intr_ = false;
    int adc_countdown_ = -1;
    uint8_t in0_ = 0, in1_ = 0, dswa_ = 0xff, dswb_ = 0xdf;
    uint8_t accel_ = 0, steer_ = 0x80;
    int cloud_blend_ = 0, cloud_ds_ = 0;
    bool cloud_visible_ = false;

    std::unique_ptr<BusMain> bus_main_;
    std::unique_ptr<BusSub> bus_sub_;
    std::unique_ptr<M68000> cpu_main_, cpu_sub_;
    konami::WecSound sound_;

    // render snapshot / depth
    std::array<uint32_t, 2048> rgb_{};
    std::vector<Sprite> frame_sprites_;
    float line_inv_[224] = {};
    int16_t strip_l_[256] = {}, strip_r_[256] = {}; // road surface extent of each road graphics row (-1: none)
    bool road_active_ = false;
    Feedback fb_;
    uint8_t last_vib_ = 0;
    float vib_level_ = 0.0f;      // decays after each toggle of the vibration output
    int vib_events_ = 0;
};

} // namespace vp
