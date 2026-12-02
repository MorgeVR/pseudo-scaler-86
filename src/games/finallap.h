// Pseudo Scaler 86 - Final Lap (Namco, 1987) and Final Lap 2 (1990),
// Namco System 2.
//
// Hybrid like the other modules: the master and slave 68000s, the 6809
// sound CPU and the C65 I/O MCU (an HD63705 on a ported MAME core) run the
// original programs. The video chips are drawn natively per eye: the C123
// tilemaps, the C45 road (one zoomed 1024-pixel line per scanline) and the
// zoomed sprites, mixed with their priorities as on the board. Follows MAME's
// namcos2 driver and namco video devices (BSD-3).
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
#include "machines/namco/namcos2_sound.h"

class m6805_base_device;

namespace vp {

class FinalLap : public Game {
public:
    explicit FinalLap(int version);   // 1, 2 or 3
    ~FinalLap() override;

    const GameInfo& info() const override { return info_; }
    bool load(const std::string& rom_path, std::string& err) override;
    void reset() override;
    void run_frame(const Inputs& in) override;
    void begin_render(const stereo::Settings& s) override;
    void render(const RenderOptions& opt, Image& out) override;
    bool frame_is_flat() const override { return !road_active_; }
    std::string stereo_debug() const override;
    int  audio_sample_rate() const override { return namco::Namcos2Sound::RATE; }
    void take_audio(std::vector<int16_t>& out) override { sound_.take_samples(out); }
    std::vector<uint8_t> save_state() const override;
    bool load_state(const std::vector<uint8_t>& data) override;
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;
    Feedback feedback() const override;
    std::vector<RamRegion> debug_ram() const override
    {
        return {{"master", 0x100000, ram_m_.data(), ram_m_.size(), true},
                {"slave", 0x100000, ram_s_.data(), ram_s_.size(), true},
                {"dpram", 0x0000, dpram_.data(), dpram_.size(), false}};
    }

    struct Bus68;
    struct McuBus;

    // C148 bus manager / interrupt controller (one per 68000)
    struct C148 {
        uint8_t cpu = 0, ex = 0, pos = 0, sci = 0, vblank = 0, bus = 0;
    };

    struct Sprite {
        int index;
        int x, y;              // native screen position (signed)
        int sizex, sizey;      // zoom fields
        uint32_t code;
        int color, pri;
        bool flipx, flipy, big;
        int quad;              // 16x16 quadrant
    };

    // bus handlers
    uint16_t read16(int cpu, uint32_t a);
    void write16(int cpu, uint32_t a, uint16_t v, uint16_t mask);
    uint8_t mcu_read(uint16_t a);
    void mcu_write(uint16_t a, uint8_t v);

private:
    void c148_w(int cpu, uint32_t off, uint16_t v, bool low_lane);
    uint16_t c148_r(int cpu, uint32_t off);
    void set_level(int cpu, int level, bool on);
    void sound_reset_w(uint8_t v);
    void system_reset_w(uint8_t v);
    void c116_w(int off, uint8_t v);
    uint8_t c116_r(int off) const;
    uint16_t prot_r(uint32_t off);
    void apply_inputs(const Inputs& in);
    int posirq_line() const { return (c116_regs_[5] - 32) & 0xff; }
    struct Snap {
        std::array<uint16_t, 0x8000> vram;
        std::array<uint16_t, 0x20> ctrl;
        std::array<uint32_t, 0x2000> rgb;
        std::array<uint16_t, 8> regs;
        std::array<uint16_t, 0x8000> spriteram;
        std::array<uint16_t, 0x10000> road;
        uint16_t gfx_ctrl;
    };
    void take_snap(Snap& sn) const;
    uint16_t road_pen(const Snap& sn, uint32_t sx16, uint32_t srcy) const;
    void list_sprites(const Snap& sn, std::vector<Sprite>& out) const;
    float road_line_inv(const Snap& sn, int y) const;
    float layer_inv(int i) const { return i >= 4 ? 1.0f : 0.0f; }
    void render_part(const RenderOptions& opt, int s, const Snap& sn, const std::vector<Sprite>& sprites, int ry0, int ry1, bool view,
                     std::vector<uint16_t>& pen, std::vector<uint8_t>& pri, std::vector<uint16_t>& spr) const;

    int version_;
    bool fl2_;                                // Final Lap 2 / 3 hardware details
    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> rom_m_, rom_s_, snd_rom_, voices_, data_rom_, mcu_int_, mcu_ext_, clut_, nv_default_;
    std::vector<uint8_t> tiles_, masks_;       // C123: 8x8x8 raw tiles, 1bpp masks
    std::vector<uint8_t> spr_;                 // sprites: 32x32 bytes each
    std::array<uint8_t, 0x2000> scalelut_{};

    // memory
    std::vector<uint8_t> ram_m_, ram_s_;
    std::array<uint8_t, 0x2000> nvram_{};
    std::array<uint8_t, 0x800> dpram_{};
    std::array<uint16_t, 0x8000> c123_vram_{};
    std::array<uint16_t, 0x20> c123_ctrl_{};
    std::array<uint8_t, 0x2000> pal_r_{}, pal_g_{}, pal_b_{};
    std::array<uint16_t, 8> c116_regs_{};
    std::array<uint16_t, 0x2000> c139_ram_{};
    std::array<uint16_t, 0x8000> spriteram_{};
    std::array<uint16_t, 0x10000> road_{};     // C45: tilemap, tiles, line RAM
    uint16_t gfx_ctrl_ = 0;
    uint8_t prot_count_ = 0;
    C148 c148_[2];
    bool slave_reset_ = true;
    // MCU
    std::array<uint8_t, 0x40> mcu_regs_{};
    std::array<uint8_t, 0x180> mcu_ram_{};
    int adc_ctrl_ = 0, adc_data_ = 0xaa, adc_complete_ = 0;
    bool mcu_reset_ = true;
    // inputs
    uint8_t port_b_ = 0xff, port_c_ = 0xff, port_h_ = 0xff, dsw_ = 0xff;
    uint8_t an_[8] = {0xff, 0xff, 0xff, 0xff, 0xff, 0x80, 0x00, 0x00};

    int line_ = 0;
    std::unique_ptr<Bus68> bus_m_, bus_s_;
    std::unique_ptr<M68000> cpu_m_, cpu_s_;
    std::unique_ptr<McuBus> mcu_bus_;
    std::unique_ptr<m6805_base_device> mcu_;
    int mcu_budget_ = 0;
    namco::Namcos2Sound sound_;

    // render snapshot / depth
    std::unique_ptr<Snap[]> snap_{new Snap[2]()};
    int split_ = -1;                          // last line of the top part (-1: none)
    std::vector<Sprite> frame_sprites_[2];
    float line_inv_[224] = {};
    bool road_active_ = false;
    float horizon_inv_ = 0.03f;
    Feedback fb_;
};

} // namespace vp
