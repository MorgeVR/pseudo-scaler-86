// Pseudo Scaler 86 - TX-1 (Tatsumi, 1983), three-screen, shown as one 768x240
// panorama. Same two-8086 + maths unit + Z80 architecture as Buggy Boy.
//
// ROM sets: any of the Tatsumi rev. B / rev. C boards or the Atari/Namco/
// Taito licence, gathered from tx1.zip / tx1jc.zip / tx1jb.zip / tx1a.zip
// (MAME's names changed over the years). MAME 0.139's tx1 set lacks two
// object chips; those were dumped later and come with tx1jc / tx1jb.
#pragma once
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "core/i8086.h"
#include "core/rom.h"
#include "game.h"
#include "machines/tatsumi/math_box.h"
#include "machines/tatsumi/tx1_sound.h"
#include "machines/tatsumi/tx1_video.h"

namespace vp {

class TX1 : public Game {
public:
    TX1();
    ~TX1() override;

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
        return {{"main", 0, reinterpret_cast<const uint8_t*>(main_ram_.data()), main_ram_.size() * 2, false},
                {"common", 0x10000, reinterpret_cast<const uint8_t*>(rcram_.data()), rcram_.size() * 2, false}};
    }
    void dump_sprites(FILE* f) const override;
    void dump_road(FILE* f) const override;

    struct MainBus;
    struct MathBus;

private:
    void apply_inputs(const Inputs& in);
    void analyse_depth();
    float object_inv(const tatsumi::BBObjInfo& o) const;

    bool atari_ = false;
    int variant_ = -1;
    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> main_rom_, math_rom_;

    std::vector<uint16_t> main_ram_ = std::vector<uint16_t>(0x1800);   // three 4 KB blocks
    std::vector<uint16_t> vram_ = std::vector<uint16_t>(0x1000);
    std::vector<uint16_t> rcram_ = std::vector<uint16_t>(0x800);
    std::vector<uint16_t> math_ram_ = std::vector<uint16_t>(0x400);
    std::vector<uint16_t> objram_ = std::vector<uint16_t>(0x180);

    tatsumi::TX1Math math_;
    tatsumi::TX1Video video_;
    tatsumi::TX1Sound sound_;
    std::unique_ptr<MainBus> main_bus_;
    std::unique_ptr<MathBus> math_bus_;
    std::unique_ptr<I8086> main_cpu_, math_cpu_;

    uint16_t dsw_ = 0;
    float wheel_ = 0.0f, accel_ = 0.0f, brake_ = 0.0f;

    std::vector<uint16_t> snap_vram_ = std::vector<uint16_t>(0x1000);
    std::vector<uint16_t> snap_obj_ = std::vector<uint16_t>(0x180);
    std::vector<uint8_t> chr_ = std::vector<uint8_t>(size_t(tatsumi::TX1Video::W) * tatsumi::TX1Video::H);
    std::vector<uint8_t> rod_ = std::vector<uint8_t>(size_t(tatsumi::TX1Video::W) * tatsumi::TX1Video::H);

    static constexpr int H = tatsumi::TX1Video::H;
    float line_inv_[H] = {};
    bool road_active_ = false;
    int horizon_ = -1;
    Feedback fb_;
    float h0_ = -1.0f;
    std::vector<uint8_t> obj_buf_[2];
};

} // namespace vp
