// Pseudo Scaler 86 - Buggy Boy video hardware (Tatsumi TC042 video board).
//
// Three 256x240 monitors side by side form one 768x240 picture. The board
// has four layers that a PROM-like priority network combines per pixel:
//   - a 2bpp character layer covering all three screens (HUD at the top,
//     a horizontally scrolling backdrop band, text),
//   - the road, generated per scanline by counters and PAL logic from a
//     road list in shared RAM (one road strip ROM, three screen offsets),
//   - zoomed objects built from 8x8 tiles through several lookup ROMs,
//   - a vertical sky gradient.
// The road generator is stateful across lines and frames (accumulators,
// LFSR, wall counters), so it runs once per frame at the end of the visible
// area, exactly when the original's beam has finished. Characters and
// objects are stateless and are drawn per eye at render time, so the
// stereo renderer can place every object and scanline at its own depth.
//
// The pixel logic is a reimplementation of the board as documented by the
// equations in MAME's tx1 video driver (video/tx1.c).
#pragma once
#include <cstdint>
#include <vector>

#include "core/state.h"

namespace vp::tatsumi {

struct BBObjInfo {
    int index;        // slot in object RAM
    int code;         // object number
    int y;            // first line (native)
    int x;            // left edge (native, 0..767 wraps at 2048)
    int x_scale;      // 0x80 = 1:1
    uint16_t y_scale, y_step;
    int bottom = -1;  // last line drawn (list_objects only)
};

// Receives object pixels as they are drawn (front-most last).
struct BBObjSink {
    virtual ~BBObjSink() = default;
    virtual void begin_object(const BBObjInfo& o) = 0;
    virtual void pixel(int x, int y, uint8_t value) = 0; // value: 0x40 | colour (6 bits)
};

class BBVideo {
public:
    static constexpr int SCREEN_W = 256, SCREENS = 3, W = SCREEN_W * SCREENS, H = 240; // W: largest width

    // Buggy Boy Junior: one 256-pixel screen, its own road board (TC042 single)
    void set_junior(bool j) { junior_ = j; w_ = j ? SCREEN_W : W; }
    bool junior() const { return junior_; }
    int width() const { return w_; }

    struct Regions {
        const std::vector<uint8_t>* road = nullptr;
        const std::vector<uint8_t>* proms = nullptr;
        const std::vector<uint8_t>* obj_luts = nullptr;
        const std::vector<uint8_t>* obj_map = nullptr;
        const std::vector<uint8_t>* obj_tiles = nullptr;
        const std::vector<uint8_t>* char_tiles = nullptr;
    };
    void attach(const Regions& r);
    void reset();

    // register writes (offsets are byte offsets inside each window)
    void gas_w(uint32_t offset, uint16_t data);     // math CPU 2400-24ff; returns true if TEST is cleared
    bool gas_clears_test(uint32_t offset) const { return (offset & 0xe0) == 0xe0; }
    void sky_w(uint16_t data) { r_.sky = uint8_t(data); }
    void slincs_w(int word, uint16_t data);
    void scolst_w(uint16_t data) { r_.scol = data; }

    // End of the visible area: generate this frame's road from the road list
    // in shared RAM (0x800 words), then the VSYNC updates.
    void frame_update(const uint16_t* rcram);

    // Stateless layers.
    void draw_chars(const uint16_t* vram, uint8_t* out /* W*H */) const;
    void draw_objects(const uint16_t* objram, BBObjSink& sink) const;
    void list_objects(const uint16_t* objram, std::vector<BBObjInfo>& out) const;

    // This frame's road layer (W*H): 0 = no road, else 0x40 | colour bits.
    const uint8_t* road() const { return rod_.data(); }
    uint8_t sky() const { return frame_sky_; }

    // Priority / colour mixing of one pixel (MAME bb_combine_layers).
    uint8_t combine(uint8_t chr, uint8_t rod, uint8_t obj, int y, uint8_t sky) const;

    // Mix a whole row of already-sampled layer values straight to RGBA.
    void combine_row(const uint8_t* chr, const uint8_t* rod, const uint8_t* obj, int n, int y, uint8_t sky, uint32_t* out) const;

    const uint32_t* palette() const { return pal_; }
    uint32_t road_rgb(uint8_t r) const { return pal_[0x40 | (r & 0x3f)]; } // colour of a road layer pixel

    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    struct Regs {
        uint32_t ba_val = 0, ba_inc = 0, bank_mode = 0;
        uint16_t h_val = 0, h_inc = 0, h_init = 0;
        uint8_t wa8 = 0, wa4 = 0;
        uint8_t slin = 0, slin_inc = 0;
        uint16_t wave_lfsr = 0, scol = 0;
        uint8_t sky = 0;
        uint16_t gas = 0;
        uint8_t flags = 0, shift = 0;
    };
    void draw_road(const uint16_t* rcram);
    void draw_road_junior(const uint16_t* rcram);
    void road_pixels(int screen, int ls161, uint8_t rva0_6, uint8_t sld, uint32_t& rorev, uint8_t& rc0, uint8_t& rc1,
                     uint8_t& rc2, uint8_t& rc3) const;

    Regions g_;
    Regs r_;
    bool junior_ = false;
    int w_ = W;
    uint8_t frame_sky_ = 0;
    std::vector<uint8_t> rod_ = std::vector<uint8_t>(size_t(W) * H, 0);
    uint32_t pal_[256] = {};
    uint8_t chr_col_[256] = {}; // character colour: (bits 7-6 >> 2) + LUT PROM
};

} // namespace vp::tatsumi
