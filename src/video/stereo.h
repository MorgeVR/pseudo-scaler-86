// Pseudo Scaler 86 - layered stereo 3D for pseudo-3D arcade games.
//
// Pseudo-3D racers draw flat layers (sky, road, scaled sprites, HUD), but each
// layer carries enough information to recover a believable depth. The engine
// renders the frame once per eye and shifts every element horizontally by its
// parallax, then packs the two eyes for the chosen output.
//
// Depth convention ("inv" = inverse depth relative to the player's vehicle):
//   inv = 1   screen plane (the player's car; the HUD by default sits a
//             little behind it, see Settings::hud)
//   inv = 0   infinity (separation = Settings::depth)
//   inv > 1   in front of the screen, clamped by Settings::popout
// The horizontal shift for an eye is  sign * 0.5 * separation * (1 - inv).
//
// Each game module supplies depth:
//   - sprites: from world depth when the game logic exposes it, else from scale
//   - road:    per scanline, from the road's on-screen width (proportional to
//              inverse depth) calibrated against sprites standing on it
//   - tilemaps: fixed far depths; text layers on the screen plane
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "video/image.h"

namespace vp::stereo {

enum class Mode : int {
    Off = 0,
    HalfSBS = 1,      // half side-by-side, left eye left (3D TVs, VR "SBS" screens)
    HalfSBSCross = 2, // eyes swapped, for cross-eye free viewing
    HalfTAB = 3,      // half top-and-bottom, left eye on top
    FullSBS = 4,      // full-resolution side-by-side (double-width frame)
    Anaglyph = 5,     // red/cyan glasses
    Count
};

const char* mode_name(Mode m);

struct Settings {
    Mode mode = Mode::Off;
    int  depth = 28;   // separation at infinity, native pixels (0-50)
    int  popout = 25;  // how far in front of the screen things may come, % of car depth (0-200)
    int  hud = 60;     // how far the HUD sits behind the screen plane, % of the way to infinity (0-100)
    float strength = 1.0f; // runtime fade-in factor applied to the separation (not saved)
    bool enabled() const { return mode != Mode::Off; }
};

// Fixed layer depths
constexpr float INV_FAR      = 0.00f; // far backdrop
constexpr float INV_NEAR_BG  = 0.03f; // nearer skyline / hills
constexpr float INV_SCREEN   = 1.00f; // the player's car

struct Eye {
    int   sign = 0;          // -1 left, +1 right, 0 mono
    float separation = 0.0f; // native pixels at infinity
    float inv_max = 1.5f;
    float inv_hud = 1.0f;    // depth of HUD / text layers

    bool mono() const { return sign == 0; }
    float shift(float inv) const
    {
        if (sign == 0) return 0.0f;
        inv = std::clamp(inv, 0.0f, inv_max);
        return float(sign) * 0.5f * separation * (1.0f - inv);
    }
    int shift_px(float inv, int scale) const { return int(std::lround(shift(inv) * float(scale))); }
};

Eye make_eye(const Settings& s, int sign);

// Per-scanline road depth estimated from the road's on-screen width.
class RoadDepth {
public:
    static constexpr int MAX_LINES = 512;
    static constexpr int MAX_ROADS = 2;
    static constexpr int MAX_SAMPLES = 128;

    void begin(int lines);
    void set_line(int road, int line, float width_px);   // width <= 0: no road on this line
    void add_sample(int line, float inv);               // a sprite standing on the ground at 'line'
    void solve();                                       // compute per-line inverse depth

    // Direct mode: the game knows each line's inverse depth (e.g. from the
    // road graphics row, which encodes distance). inv <= 0: no road.
    void set_line_inv(int road, int line, float inv);
    void finish_direct();

    bool  active() const { return active_; }
    float inv(int road, int line) const;
    float ref_width() const { return ref_; }
    std::string debug() const;
    void reset_calibration() { ref_ = 0.0f; }

private:
    float width_at(int line) const;

    int   lines_ = 0;
    bool  active_ = false;
    float width_[MAX_ROADS][MAX_LINES] = {};
    float inv_[MAX_ROADS][MAX_LINES] = {};
    int   sample_line_[MAX_SAMPLES] = {};
    float sample_inv_[MAX_SAMPLES] = {};
    int   samples_ = 0;
    int   used_samples_ = 0;
    float ref_ = 0.0f;
    float fallback_ = 0.0f;
    bool  direct_ = false;
};

// Pack two eye images into one output frame. 'out' is resized as needed:
// half modes keep the eye size, FullSBS doubles the width.
void compose(Mode m, const Image& left, const Image& right, Image& out);

} // namespace vp::stereo
