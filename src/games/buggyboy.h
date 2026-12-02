// Pseudo Scaler 86 - Buggy Boy / Speed Buggy (Tatsumi, 1985), three-screen
// cockpit version, shown as one 768x240 panorama.
//
// Hardware (MAME tx1.c, buggyboy): a main 8086 (game logic, characters),
// a math 8086 with the SN74S516 arithmetic unit (3D projection, object
// list, road registers), and the TC033A Z80 sound board. The main CPU
// starts the math CPU once per frame through its TEST pin; the math CPU
// stops itself again when it writes the road flags.
#pragma once
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "core/i8086.h"
#include "core/rom.h"
#include "game.h"
#include "machines/tatsumi/bb_sound.h"
#include "machines/tatsumi/bb_video.h"
#include "machines/tatsumi/math_box.h"

namespace vp {

class BuggyBoy : public Game {
public:
    explicit BuggyBoy(bool junior = false);
    ~BuggyBoy() override;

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
    uint32_t vram_end() const { return junior_ ? 0x09000 : 0x0a000; }

private:
    void apply_inputs(const Inputs& in);
    void analyse_depth();
    float object_inv(const tatsumi::BBObjInfo& o) const;

    bool junior_;
    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> main_rom_, math_rom_;

    std::vector<uint16_t> main_ram_ = std::vector<uint16_t>(0x2000);   // 16 KB
    std::vector<uint16_t> vram_ = std::vector<uint16_t>(0x1000);       // 8 KB
    std::vector<uint16_t> rcram_ = std::vector<uint16_t>(0x800);       // 4 KB shared road / common RAM
    std::vector<uint16_t> math_ram_ = std::vector<uint16_t>(0x400);    // 2 KB
    std::vector<uint16_t> objram_ = std::vector<uint16_t>(0x180);      // 0x300 bytes

    tatsumi::BuggyBoyMath math_;
    tatsumi::BBVideo video_;
    tatsumi::BBSound sound_;

    std::unique_ptr<MainBus> main_bus_;
    std::unique_ptr<MathBus> math_bus_;
    std::unique_ptr<I8086> main_cpu_, math_cpu_;

    uint16_t dsw_ = 0;
    float wheel_ = 0.0f;   // steering encoder position (counts)
    float accel_ = 0.0f, brake_ = 0.0f; // pedal counters
    bool gear_ = false;

    // frame snapshot for rendering (taken at the end of the visible area)
    std::vector<uint16_t> snap_vram_ = std::vector<uint16_t>(0x1000);
    std::vector<uint16_t> snap_obj_ = std::vector<uint16_t>(0x180);
    std::vector<uint8_t> chr_ = std::vector<uint8_t>(size_t(tatsumi::BBVideo::W) * tatsumi::BBVideo::H);
    std::vector<uint8_t> rod_ = std::vector<uint8_t>(size_t(tatsumi::BBVideo::W) * tatsumi::BBVideo::H);
    uint8_t sky_ = 0;

    // depth
    static constexpr int H = tatsumi::BBVideo::H;
    float line_inv_[H] = {};
    bool road_active_ = false;
    int horizon_ = -1;
    Feedback fb_;
    float h0_ = -1.0f;      // vanishing line (smoothed)
    std::vector<uint8_t> obj_buf_[2];
};

} // namespace vp
