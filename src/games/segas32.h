// Pseudo Scaler 86 - Sega System 32 driving games: F1 Exhaust Note (1991),
// F1 Super Lap (1993), Rad Mobile (1990), Rad Rally (1991) and Capcom's
// Slip Stream (1995).
//
// One System 32 board (V60 main CPU, Z80 sound board, video chips) per
// game; F1 Exhaust Note's cabinet is a twin, two complete boards joined by
// a small board of shared RAM, and both run here (the second seat's screen
// is not shown and its sound is muted). The picture is drawn with the
// layered stereo renderer. Follows MAME's segas32 driver (BSD-3).
#pragma once
#include <cstdint>
#include <array>
#include <cstdio>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/rom.h"
#include "game.h"
#include "machines/sega/s32_sound.h"
#include "machines/sega/s32_video.h"

namespace vp {

class S32Board;

enum class S32Title { F1en, F1Lap, RadMobile, RadRally, SlipStream };

class Sega32 : public Game {
public:
    explicit Sega32(S32Title t);
    ~Sega32() override;

    const GameInfo& info() const override { return info_; }
    bool load(const std::string& rom_path, std::string& err) override;
    void reset() override;
    void run_frame(const Inputs& in) override;
    void begin_render(const stereo::Settings& s) override;
    void render(const RenderOptions& opt, Image& out) override;
    bool frame_is_flat() const override { return !road_active_; }
    std::string stereo_debug() const override;
    int  audio_sample_rate() const override { return sega::S32Sound::RATE; }
    void take_audio(std::vector<int16_t>& out) override;
    std::vector<uint8_t> save_state() const override;
    bool load_state(const std::vector<uint8_t>& data) override;
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;
    Feedback feedback() const override;
    std::vector<RamRegion> debug_ram() const override;

    // the link board between the two System 32s (F1 Exhaust Note)
    std::array<uint16_t, 0x800> comms{};
    S32Title title() const { return title_; }

private:
    float line_inv(int y) const;

    S32Title title_;
    int boards_ = 1;
    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> main_rom_, snd_rom_, tiles_, sprites_, eeprom_init_;
    std::unique_ptr<S32Board> board_[2];
    bool last_gear_ = false;
    int gear_pulse_up_ = 0, gear_pulse_down_ = 0;

    // render state
    std::vector<sega::S32Video::SpriteInfo> frame_sprites_;
    std::unordered_map<const uint16_t*, float> sprite_inv_;   // -1: per line (ground), -2: HUD
    int mirror_bottom_ = -1;
    float horizon_ = 114.0f;
    float line_inv_[224] = {};
    int road_layer_ = -1;
    bool road_active_ = false;
    float horizon_inv_ = 0.03f;
    Feedback fb_;
};

} // namespace vp
