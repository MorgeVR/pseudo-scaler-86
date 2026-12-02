// Pseudo Scaler 86 - game module interface.
//
// A game module owns its machine (CPUs, chips, memory) and its renderer. The
// frontend only knows this interface, so new games plug in without touching
// the frontend, stereo code or core.
#pragma once
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "video/image.h"
#include "video/stereo.h"

namespace vp {

// Controls common to driving games. Analogue values are normalised.
struct Inputs {
    float steer = 0.0f;   // -1 full left .. +1 full right
    float accel = 0.0f;   // 0..1
    float brake = 0.0f;   // 0..1
    bool  gear_high = false; // two-position gear lever
    bool  turbo = false;  // game-specific extra button (turbo, nitro, ...)
    bool  coin1 = false, coin2 = false;
    bool  start1 = false;
    bool  service = false; // service coin
    bool  test = false;    // test / service mode switch
    // flight games (ControlStyle::Flight)
    float stick_y = 0.0f;  // -1 up .. +1 down (as the player pushes it)
    bool  fire = false;
    bool  fire2 = false;
};

enum class ControlStyle { Driving, Flight };

struct GameInfo {
    std::string id;          // short name, e.g. "chasehq" (also the ROM zip name)
    std::string title;       // "Chase H.Q. (World)"
    std::string year, maker;
    int native_width = 0;    // visible area
    int native_height = 0;
    double refresh = 60.0;
    double aspect = 4.0 / 3.0; // display aspect of the whole picture (three 4:3 monitors = 4.0)
    ControlStyle controls = ControlStyle::Driving;
};

// What the game is doing, for force feedback. Filled from the game's RAM
// (speed) and its road picture (bends, where the car is on the road).
struct Feedback {
    float speed_kmh = -1.0f;   // < 0: unknown
    float top_kmh = 300.0f;    // the game's top speed, for scaling
    bool  road = false;        // curve / lateral are valid this frame
    float curve = 0.0f;        // road bend ahead: + right, -1..1
    float lateral = 0.0f;      // car across the road: 0 centre, +-1 at the edges, beyond = off the road
    float rumble = 0.0f;       // the game's own shaker / vibration output, 0..1
};

struct RenderOptions {
    int scale = 1;               // internal resolution multiplier
    stereo::Eye eye;             // which eye and its parallax parameters
};

class Game {
public:
    virtual ~Game() = default;
    virtual const GameInfo& info() const = 0;

    // Load ROMs from a MAME zip or directory and build the machine.
    virtual bool load(const std::string& rom_path, std::string& err) = 0;
    virtual void reset() = 0;

    // Emulate / run one video frame.
    virtual void run_frame(const Inputs& in) = 0;

    // Called once per displayed frame before rendering any eye: snapshot the
    // video state and work out depths (road calibration etc.).
    virtual void begin_render(const stereo::Settings& s) = 0;

    // Render the current frame for one eye into 'out' (resized by the game).
    virtual void render(const RenderOptions& opt, Image& out) = 0;

    // True when the current frame should be shown flat (no 3D road on screen).
    virtual bool frame_is_flat() const = 0;

    // Audio: interleaved stereo int16 at audio_sample_rate(); take_audio moves
    // everything produced since the last call into 'out' (appending).
    virtual int  audio_sample_rate() const { return 0; }
    virtual void take_audio(std::vector<int16_t>& out) { (void)out; }

    // Save states (whole machine). Empty vector / false = unsupported.
    virtual std::vector<uint8_t> save_state() const { return {}; }
    virtual bool load_state(const std::vector<uint8_t>& data) { (void)data; return false; }

    // One-line description of the current depth calibration (for logging).
    virtual std::string stereo_debug() const { return {}; }

    // Force feedback signals for the frame last prepared by begin_render().
    virtual Feedback feedback() const { return {}; }

    // Main CPU work RAM, for tools that search it (e.g. for the speed
    // variable used by force feedback). base = address as the CPU sees it.
    struct RamRegion { const char* name; uint32_t base; const uint8_t* data; size_t size; bool big_endian; };
    virtual std::vector<RamRegion> debug_ram() const { return {}; }

    // Debugging aids for the headless runner (optional).
    virtual void dump_sprites(std::FILE* f) const { (void)f; }
    virtual void dump_road(std::FILE* f) const { (void)f; }
};

// Registry
struct GameEntry {
    const char* id;
    const char* title;
    std::unique_ptr<Game> (*create)();
    const char* alt_zips = nullptr; // other zip names that also hold this game (space separated)
};
const std::vector<GameEntry>& game_registry();
std::unique_ptr<Game> create_game(const std::string& id);

} // namespace vp
