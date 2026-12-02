// Pseudo Scaler 86 - TX-1 video hardware (Tatsumi, three screens).
//
// Same layer scheme as Buggy Boy (characters, road, zoomed objects; no sky
// layer) but an older road generator: two road counters (the road and a
// second road for forks), each drawing slices from three slice-map ROMs and
// pixel PROMs, plus tunnel / wall position counters. The road generator is
// stateful per frame; characters and objects are stateless.
//
// The pixel logic is a reimplementation of the board as documented by the
// equations in MAME's tx1 video driver (video/tx1.c).
#pragma once
#include <cstdint>
#include <vector>

#include "core/state.h"
#include "machines/tatsumi/bb_video.h" // BBObjInfo / BBObjSink

namespace vp::tatsumi {

class TX1Video {
public:
    static constexpr int SCREEN_W = 256, W = 768, H = 240;

    struct Regions {
        const std::vector<uint8_t>* gfx3 = nullptr;      // road slice maps
        const std::vector<uint8_t>* proms = nullptr;
        const std::vector<uint8_t>* user3 = nullptr;     // object LUTs (ic48, ic281)
        const std::vector<uint8_t>* obj_map = nullptr;
        const std::vector<uint8_t>* obj_tiles = nullptr;
        const std::vector<uint8_t>* char_tiles = nullptr;
    };
    void attach(const Regions& r);
    void reset();

    void bankcs_w(uint32_t offset, uint16_t data);   // math 2400-27ff (byte offset)
    void flgcs_w(uint16_t data) { r_.flags = uint8_t(data); }
    void slincs_w(int word, uint16_t data);
    void slock_w(uint16_t data) { r_.slock = data & 1; }
    void scolst_w(uint16_t data) { r_.scol = data & 0x0707; }

    void frame_update(const uint16_t* rcram);
    void draw_chars(const uint16_t* vram, uint8_t* out) const;
    void draw_objects(const uint16_t* objram, BBObjSink& sink) const;
    void list_objects(const uint16_t* objram, std::vector<BBObjInfo>& out) const;
    const uint8_t* road() const { return rod_.data(); }
    bool scroll_lock() const { return frame_slock_; }

    uint8_t combine(uint8_t chr, uint8_t rod, uint8_t obj) const;
    void combine_row(const uint8_t* chr, const uint8_t* rod, const uint8_t* obj, int n, uint32_t* out) const;
    const uint32_t* palette() const { return pal_; }
    uint32_t road_rgb(uint8_t r) const { return pal_[combine(0, r, 0)]; } // colour of a road layer pixel

    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    struct Regs {
        uint16_t scol = 0;
        uint32_t slock = 0;
        uint8_t flags = 0;
        uint32_t ba_val = 0, ba_inc = 0, bank_mode = 0;
        uint16_t h_val = 0, h_inc = 0;
        uint8_t slin_val = 0, slin_inc = 0;
    };
    void draw_road(const uint16_t* rcram);

    Regions g_;
    Regs r_;
    bool frame_slock_ = false;
    std::vector<uint8_t> rod_ = std::vector<uint8_t>(size_t(W) * H, 0);
    uint32_t pal_[256] = {};
};

} // namespace vp::tatsumi
