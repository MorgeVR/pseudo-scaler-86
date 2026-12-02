// Pseudo Scaler 86 - Chase H.Q. (Taito, 1988) on emulated Taito Z hardware.
//
// Hybrid stage: the original 68000 programs run on two Musashi cores; all
// Taito Z video hardware is reimplemented natively so it can be rendered at
// higher resolution and per eye for stereo 3D.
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

class ChaseHQ : public Game {
public:
    ChaseHQ();
    ~ChaseHQ() override;

    const GameInfo& info() const override { return info_; }
    bool load(const std::string& rom_path, std::string& err) override;
    void reset() override;
    void run_frame(const Inputs& in) override;
    void begin_render(const stereo::Settings& s) override;
    void render(const RenderOptions& opt, Image& out) override;
    bool frame_is_flat() const override { return !road_depth_.active(); }
    std::string stereo_debug() const override;
    int  audio_sample_rate() const override { return sound_.sample_rate(); }
    void take_audio(std::vector<int16_t>& out) override { sound_.take_samples(out); }
    std::vector<uint8_t> save_state() const override;
    bool load_state(const std::vector<uint8_t>& data) override;
    Feedback feedback() const override;
    std::vector<RamRegion> debug_ram() const override
    {
        return {{"A", 0x100000, ram_a_lo_.b.data(), ram_a_lo_.size(), true}, {"shared", 0x108000, shared_.b.data(), shared_.size(), true},
                {"Ahi", 0x10c000, ram_a_hi_.b.data(), ram_a_hi_.size(), true}};
    }

    // ---- debugging / tooling ----
    struct Stats {
        uint32_t pc_a = 0, pc_b = 0;
        bool cpu_b_running = false;
        uint32_t sound_commands = 0;
        uint8_t last_sound_command = 0;
        int sprites_used = 0;
        uint16_t game_active = 0;
        uint16_t pc_z80 = 0;
        taitoz::TaitoSound::Counters snd;
    };
    Stats stats() const;
    uint16_t read_shared16(uint32_t addr) const; // CPU A address space view of RAM
    void dump_sprites(FILE* f) const override;
    float debug_road_inv(int line) const { return road_depth_.inv(0, line); }
    float debug_ref() const { return road_depth_.ref_width(); }
    // raw road RAM words for a visible line (road A): clipr, clipl, body, gfx
    std::array<uint16_t, 4> debug_road_line(int line) const
    {
        const uint16_t ctrl = rod_.ram.w(0xfff);
        const int i = (road_params_.y_offs * 4 + ((ctrl & 0x0300) << 2) + (line + FIRST_ROW_PUBLIC) * 4) & 0xfff;
        return {rod_.ram.w(i), rod_.ram.w(i + 1), rod_.ram.w(i + 2), rod_.ram.w(i + 3)};
    }
    static constexpr int FIRST_ROW_PUBLIC = 16;
    std::array<uint16_t, 4> debug_road_line_b(int line) const
    {
        const uint16_t ctrl = rod_.ram.w(0xfff);
        if (!(ctrl & 0x800)) return {0, 0, 0, 0};
        const int i = (road_params_.y_offs * 4 + ((ctrl & 0x0c00) << 0) + (line + FIRST_ROW_PUBLIC) * 4) & 0xfff;
        return {rod_.ram.w(i), rod_.ram.w(i + 1), rod_.ram.w(i + 2), rod_.ram.w(i + 3)};
    }
    uint16_t debug_road_ctrl() const { return rod_.ram.w(0xfff); }
    // testing aid: write a word into CPU A RAM (e.g. to hold the timer)
    void debug_poke16(uint32_t a, uint16_t v)
    {
        if (a >= 0x100000 && a < 0x108000) ram_a_lo_.w16(a - 0x100000, v);
        else if (a >= 0x108000 && a < 0x10c000) shared_.w16(a - 0x108000, v);
        else if (a >= 0x10c000 && a < 0x110000) ram_a_hi_.w16(a - 0x10c000, v);
    }
    // per tagged sprite: (bottom line, world inv, road inv at bottom)
    std::vector<std::array<float, 3>> debug_contacts() const;

    // Bus implementations need access to internals
    struct BusA;
    struct BusB;

    // World-depth tags for sprite RAM entries (filled by instruction hooks).
    struct SpriteTag { bool valid = false; int32_t relz = 0; uint16_t w[4] = {}; };
    const SpriteTag& sprite_tag(int i) const { return tags_[i & 255]; }
    // called from the CPU A bus
    void note_proj_read(uint32_t addr)
    {
        if (!in_build_) return;
        last_proj_relz_ = (int32_t(addr) - 0x54100) / 8 * 16;
        have_proj_ = true;
    }
    void on_list_write(uint32_t addr) { if (in_build_ && addr >= 0x101ff8 && addr < 0x1027f8) note_list_write(addr); }
    bool world_depth_enabled = true;

private:
    void install_hooks();
    uint32_t ram_a32(uint32_t addr) const { return (uint32_t(read_shared16(addr)) << 16) | read_shared16(addr + 2); }
    float world_inv(int32_t relz) const;
    void apply_inputs(const Inputs& in);
    void cpua_ctrl_w(uint16_t v);
    void draw_sprites(Canvas& c, const stereo::Eye& eye) const;
    float sprite_inv(int zoomy) const;
    // render() may be called for both eyes at once from two threads:
    // it only reads machine state and writes its own per-eye canvas.

    GameInfo info_;
    RomSet roms_;
    std::vector<uint8_t> rom_a_, rom_b_, road_rom_, spritemap_;
    GfxSet gfx_scr_, gfx_obja_, gfx_objb_;

    taitoz::Mem16 ram_a_lo_{0x8000}, ram_a_hi_{0x4000}, shared_{0x4000}, ram_b_{0x4000}, spriteram_{0x800};
    taitoz::TC0100SCN scn_;
    taitoz::TC0150ROD rod_;
    taitoz::TC0110PCR pcr_;
    taitoz::TaitoIOC ioc_;
    taitoz::TC0140SYT syt_;
    taitoz::TaitoSound sound_;
    uint16_t cpua_ctrl_ = 0xff;
    uint32_t rng_ = 0x12345678;

    std::unique_ptr<BusA> bus_a_;
    std::unique_ptr<BusB> bus_b_;
    std::unique_ptr<M68000> cpu_a_, cpu_b_;

    // rendering
    taitoz::RoadParams road_params_;
    stereo::RoadDepth road_depth_;
    stereo::Settings stereo_;
    Canvas canvas_[2];
    uint8_t last_sound_ = 0;

    // depth capture
    std::vector<int32_t> list_depth_;      // per 8-byte slot of CPU A RAM 0x100000-0x107fff
    bool pending_obj_ = false;     // object relZ from obj-0x8600 is valid
    int32_t pending_relz_ = 0;
    bool in_build_ = false;        // between build_sprite_list and the upload
    bool have_proj_ = false;       // this object read the projection table
    int32_t last_proj_relz_ = 0;
    struct DepthStats { uint64_t from_table = 0, from_object = 0, untagged = 0; } depth_stats;
    void note_list_write(uint32_t addr);
    SpriteTag tags_[256];
    Feedback fb_;
};

} // namespace vp
