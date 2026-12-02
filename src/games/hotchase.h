// Pseudo Scaler 86 - Hot Chase (Konami, 1988).
//
// The WEC Le Mans board, reworked: main and sub 68000s with the same blitter,
// zoomed sprites and analogue inputs, but two Konami 051316 rotate / zoom
// layers (background, and the text / HUD layer) instead of the tile layers,
// a 4bpp road drawn from 1024-pixel lines, a 5-bit palette with a darker
// copy for shadows, and a 6809E sound board with three K007232s. Follows
// MAME's wecleman driver (Luca Elia, BSD-3).
#pragma once
#include <cstdint>
#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "core/m68000.h"
#include "core/rom.h"
#include "game.h"
#include "machines/konami/hotchase_sound.h"
#include "machines/konami/k051316.h"
#include "machines/taitoz/chips.h"

namespace vp {

class HotChase : public Game {
public:
    HotChase();
    ~HotChase() override;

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
        return {{"A", 0x040000, ram_a_.b.data(), ram_a_.size(), true},
                {"B", 0x060000, ram_b_.b.data(), ram_b_.size(), true},
                {"shared", 0x120000, shared_.b.data(), shared_.size(), true}};
    }

    struct BusMain;
    struct BusSub;
    struct Sprite {
        int x, y, total_w, total_h, tile_w, tile_h;
        uint32_t gfx;
        int pal;
        bool flipx, flipy, shadow;
        int key;
        int index;
    };

private:
    void irqctrl_w(uint8_t v);
    void blit();
    uint16_t main_read16(uint32_t a);
    void main_write16(uint32_t a, uint16_t v);
    void main_write8(uint32_t a, uint8_t v);
    void palette_w(int i, uint16_t v);
    void apply_inputs(const Inputs& in);
    void list_sprites(std::vector<Sprite>& out) const;
    float road_row_inv(int row) const;
    int road_pixel(int row, int p) const; // 4-bit pixel of road line 'row' at 0..1023

    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> rom_a_, rom_b_, snd_rom_, smp1_, smp2_, smp3_, road_;
    std::vector<uint8_t> spr_;                 // unpacked: one 4-bit pixel per byte

    taitoz::Mem16 ram_a_{0x2000}, ram_b_{0x4000}, shared_{0x4000}, pal_{0x2000}, spriteram_{0x1000};
    taitoz::Mem16 road_ram_{0x1000}, sub_ram_{0x1000}, sub_regs_{0x20};
    konami::K051316 bg_, fg_;
    uint16_t blit_regs_[9] = {};
    uint8_t irqctrl_ = 0, selected_ip_ = 0, vibration_ = 0;
    uint8_t adc_result_ = 0;
    bool adc_intr_ = false;
    int adc_countdown_ = -1;
    uint8_t in0_ = 0xff, in1_ = 0xff, dsw1_ = 0xff, dsw2_ = 0x73;
    uint8_t accel_ = 0, steer_ = 0x80;

    std::unique_ptr<BusMain> bus_main_;
    std::unique_ptr<BusSub> bus_sub_;
    std::unique_ptr<M68000> cpu_main_, cpu_sub_;
    konami::HotChaseSound sound_;

    // palette: 0x000-0xfff from RAM, 0x800-0x17ff darker copies (written in
    // order, so the halves overlap as on MAME's palette)
    std::array<uint32_t, 0x1800> pens_{};

    // render snapshot / depth
    std::array<uint32_t, 0x1800> rgb_{};
    std::vector<Sprite> frame_sprites_;
    konami::K051316::Xform bg_x_{}, fg_x_{};
    float line_inv_[224] = {};
    int16_t strip_l_[512] = {}, strip_r_[512] = {};   // any road-line pixels (-1: empty row)
    int16_t surf_l_[512] = {}, surf_r_[512] = {};     // the road surface (not grass pens a / b)
    bool road_active_ = false;
    float horizon_inv_ = 0.03f;
    Feedback fb_;
    uint8_t last_vib_ = 0;
    float vib_level_ = 0.0f;
};

} // namespace vp
