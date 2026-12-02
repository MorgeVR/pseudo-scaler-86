#include <string>
#include "frontend/config.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace vp {

static std::string trim(const std::string& s)
{
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

bool Config::load(const std::string& path)
{
    std::ifstream f(path);
    if (!f) return false;
    std::string line, section;
    while (std::getline(f, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[' && line.back() == ']') { section = line.substr(1, line.size() - 2); continue; }
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = section + "." + trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq + 1));
        // trailing comments ("1   # explanation")
        for (size_t c = val.find('#'); c != std::string::npos; c = val.find('#', c + 1))
            if (c > 0 && (val[c - 1] == ' ' || val[c - 1] == '\t')) { val = trim(val.substr(0, c)); break; }
        const int iv = std::atoi(val.c_str());
        const bool bv = val == "1" || val == "true" || val == "yes" || val == "on";
        if (key == "video.render_scale") scale = std::clamp(iv, 0, 8); // 0 = auto (older "scale" keys are ignored)
        else if (key == "video.start_fullscreen") fullscreen = bv;   // (the older "fullscreen" key is ignored: fullscreen is the default now)
        else if (key == "video.vsync") vsync = bv;
        else if (key == "video.smooth") smooth = bv;
        else if (key == "video.window_scale") window_scale = std::clamp(iv, 1, 8);
        else if (key == "stereo.mode") stereo.mode = stereo::Mode(std::clamp(iv, 0, int(stereo::Mode::Count) - 1));
        else if (key == "stereo.depth") stereo.depth = std::clamp(iv, 0, 50);
        else if (key == "stereo.popout") stereo.popout = std::clamp(iv, 0, 200);
        else if (key == "stereo.hud") stereo.hud = std::clamp(iv, 0, 100);
        else if (key == "audio.enabled") audio = bv;
        else if (key == "audio.volume") volume = std::clamp(iv, 0, 100);
        else if (key == "audio.latency_ms") latency_ms = std::clamp(iv, 20, 250);
        else if (key == "input.steer_speed") steer_speed = float(std::atof(val.c_str()));
        else if (key == "input.deadzone") deadzone = std::clamp(iv, 0, 32000);
        else if (key == "input.invert_y") invert_y = bv;
        else if (section == "wheel" || section == "ffb") {
            WheelConfig& w = wheel;
            const std::string k = key.substr(section.size() + 1);
            if (section == "wheel") {
                if (k == "enabled") w.enabled = bv;
                else if (k == "device") w.device = val;
                else if (k == "directinput") w.directinput = std::clamp(iv, 0, 2);
                else if (k == "steer_axis") w.steer_axis = std::clamp(iv, 0, 15);
                else if (k == "throttle_axis") w.throttle_axis = std::clamp(iv, -1, 15);
                else if (k == "brake_axis") w.brake_axis = std::clamp(iv, -1, 15);
                else if (k == "combined_pedals") w.combined_pedals = bv;
                else if (k == "throttle_rest_high") w.throttle_rest_high = bv;
                else if (k == "brake_rest_high") w.brake_rest_high = bv;
                else if (k == "rotation") w.rotation = std::clamp(iv, 90, 1800);
                else if (k == "lock") w.lock = std::clamp(iv, 30, 1800);
                else if (k == "deadzone") w.deadzone = std::clamp(iv, 0, 20);
                else if (k == "sensitivity") w.sensitivity = std::clamp(iv, 25, 400);
                else if (k == "linearity") w.linearity = std::clamp(iv, 0, 100);
                else if (k == "pedal_curve") w.pedal_curve = std::clamp(iv, 0, 100);
                else if (k == "gear_toggle") w.btn_gear_toggle = std::clamp(iv, -1, 127);
                else if (k == "gear_low") w.btn_gear_low = std::clamp(iv, -1, 127);
                else if (k == "gear_high") w.btn_gear_high = std::clamp(iv, -1, 127);
                else if (k == "turbo") w.btn_turbo = std::clamp(iv, -1, 127);
                else if (k == "fire") w.btn_fire = std::clamp(iv, -1, 127);
                else if (k == "fire2") w.btn_fire2 = std::clamp(iv, -1, 127);
                else if (k == "coin") w.btn_coin = std::clamp(iv, -1, 127);
                else if (k == "start") w.btn_start = std::clamp(iv, -1, 127);
                else if (k == "menu") w.btn_menu = std::clamp(iv, -1, 127);
            } else {
                if (k == "enabled") w.ffb = bv;
                else if (k == "strength") w.strength = std::clamp(iv, 0, 100);
                else if (k == "centering") w.centering = std::clamp(iv, 0, 100);
                else if (k == "damper") w.damper = std::clamp(iv, 0, 100);
                else if (k == "road") w.road = std::clamp(iv, 0, 100);
                else if (k == "rumble") w.rumble = std::clamp(iv, 0, 100);
                else if (k == "engine") w.engine = std::clamp(iv, 0, 100);
                else if (k == "min_force") w.min_force = std::clamp(iv, 0, 50);
                else if (k == "invert") w.invert = bv;
            }
        }
        else if (section == "vr") {
            const std::string k = key.substr(3);
            VrConfig& v = vr;
            if (k == "steering") v.steering = std::clamp(iv, 0, 2);
            else if (k == "lock") v.lock = std::clamp(iv, 60, 900);
            else if (k == "tilt") v.tilt = std::clamp(iv, 30, 180);
            else if (k == "smoothing") v.smoothing = std::clamp(iv, 0, 100);
            else if (k == "deadzone") v.deadzone = std::clamp(iv, 0, 20);
            else if (k == "left_hand") v.left_hand = bv;
            else if (k == "haptics") v.haptics = std::clamp(iv, 0, 100);
            else if (k == "screen_width") v.screen_width = std::clamp(iv, 50, 2000);
            else if (k == "screen_distance") v.screen_distance = std::clamp(iv, 50, 2000);
            else if (k == "screen_height") v.screen_height = std::clamp(iv, -300, 300);
            else if (k == "depth") v.depth = std::clamp(iv, 0, 150);
            else if (k == "render_scale") v.scale = std::clamp(iv, 0, 6);
        }
        else if (key == "paths.rom_dir") rom_dir = val;
        else if (key == "general.last_game") last_game = val;
        else if (section.rfind("game.", 0) == 0) {
            const std::string id = section.substr(5);
            auto it = per_game.find(id);
            if (it == per_game.end()) it = per_game.emplace(id, GameStereo{stereo.depth, stereo.hud, stereo.popout}).first;
            const std::string k = key.substr(section.size() + 1);
            if (k == "depth") it->second.depth = std::clamp(iv, 0, 50);
            else if (k == "hud") it->second.hud = std::clamp(iv, 0, 100);
            else if (k == "popout") it->second.popout = std::clamp(iv, 0, 200);
        }
    }
    return true;
}

bool Config::save(const std::string& path) const
{
    std::ofstream f(path);
    if (!f) return false;
    f << "# Pseudo Scaler 86 settings\n\n"
      << "[video]\n"
      << "render_scale = " << scale << "   # internal resolution multiplier (1-8), 0 = auto (matches the screen)\n"
      << "window_scale = " << window_scale << "\n"
      << "start_fullscreen = " << (fullscreen ? 1 : 0) << "\n"
      << "vsync = " << (vsync ? 1 : 0) << "\n"
      << "smooth = " << (smooth ? 1 : 0) << "         # linear filtering when scaling to the window\n\n"
      << "[stereo]\n"
      << "# 0 off, 1 half side-by-side, 2 half SBS cross-eye, 3 half top-and-bottom,\n"
      << "# 4 full side-by-side (double-width window), 5 anaglyph red/cyan\n"
      << "mode = " << int(stereo.mode) << "\n"
      << "# defaults for games without their own [game.<id>] section below\n"
      << "depth = " << stereo.depth << "         # separation at infinity in native pixels (0-50)\n"
      << "popout = " << stereo.popout << "        # % of the car's depth objects may come out of the screen (0-200)\n"
      << "hud = " << stereo.hud << "           # HUD depth: % of the way from the screen plane to infinity (0-100)\n\n"
      << "[audio]\n"
      << "enabled = " << (audio ? 1 : 0) << "\n"
      << "volume = " << volume << "        # 0-100\n"
      << "latency_ms = " << latency_ms << "    # audio buffer target (20-250)\n\n"
      << "[input]\n"
      << "steer_speed = " << steer_speed << "\n"
      << "deadzone = " << deadzone << "\n"
      << "invert_y = " << (invert_y ? 1 : 0) << "      # flight games: 1 = pull back to climb\n\n"
      << "[wheel]\n"
      << "enabled = " << (wheel.enabled ? 1 : 0) << "        # use a steering wheel when one is connected\n"
      << "device = " << wheel.device << "\n"
      << "steer_axis = " << wheel.steer_axis << "\n"
      << "throttle_axis = " << wheel.throttle_axis << "  # -1 = none\n"
      << "brake_axis = " << wheel.brake_axis << "\n"
      << "combined_pedals = " << (wheel.combined_pedals ? 1 : 0) << "\n"
      << "throttle_rest_high = " << (wheel.throttle_rest_high ? 1 : 0) << "\n"
      << "brake_rest_high = " << (wheel.brake_rest_high ? 1 : 0) << "\n"
      << "directinput = " << wheel.directinput << "   # Windows: 0 never, 1 switch wheels to DirectInput when needed for force feedback, 2 always\n"
      << "rotation = " << wheel.rotation << "      # the wheel's rotation as set in its driver (degrees)\n"
      << "lock = " << wheel.lock << "          # degrees of turn (lock to lock) for the game's full lock\n"
      << "deadzone = " << wheel.deadzone << "        # % around the centre\n"
      << "sensitivity = " << wheel.sensitivity << "   # steering sensitivity %\n"
      << "linearity = " << wheel.linearity << "       # 0 linear, higher = gentler around the centre\n"
      << "pedal_curve = " << wheel.pedal_curve << "     # 0 linear, higher = finer at the top of the pedal travel\n"
      << "# buttons (-1 = none)\n"
      << "gear_toggle = " << wheel.btn_gear_toggle << "\n"
      << "gear_low = " << wheel.btn_gear_low << "\n"
      << "gear_high = " << wheel.btn_gear_high << "\n"
      << "turbo = " << wheel.btn_turbo << "\n"
      << "fire = " << wheel.btn_fire << "\n"
      << "fire2 = " << wheel.btn_fire2 << "\n"
      << "coin = " << wheel.btn_coin << "\n"
      << "start = " << wheel.btn_start << "\n"
      << "menu = " << wheel.btn_menu << "\n\n"
      << "[ffb]\n"
      << "enabled = " << (wheel.ffb ? 1 : 0) << "        # force feedback (rumble on gamepads)\n"
      << "strength = " << wheel.strength << "      # overall, %\n"
      << "centering = " << wheel.centering << "     # centring spring, stiffer with speed\n"
      << "damper = " << wheel.damper << "\n"
      << "road = " << wheel.road << "          # pull of the bends\n"
      << "rumble = " << wheel.rumble << "        # off the road, crashes\n"
      << "engine = " << wheel.engine << "         # engine vibration\n"
      << "min_force = " << wheel.min_force << "      # lift small forces over the wheel's dead spot\n"
      << "invert = " << (wheel.invert ? 1 : 0) << "\n\n"
      << "[vr]\n"
      << "steering = " << vr.steering << "        # 0 two-hand wheel, 1 one-hand tilt, 2 thumbstick\n"
      << "lock = " << vr.lock << "          # two-hand wheel: degrees lock to lock\n"
      << "tilt = " << vr.tilt << "          # one-hand tilt: degrees of roll lock to lock\n"
      << "smoothing = " << vr.smoothing << "      # %\n"
      << "deadzone = " << vr.deadzone << "        # %\n"
      << "left_hand = " << (vr.left_hand ? 1 : 0) << "       # one-hand modes: steer with the left controller\n"
      << "haptics = " << vr.haptics << "        # controller vibration %\n"
      << "screen_width = " << vr.screen_width << "   # virtual screen, cm\n"
      << "screen_distance = " << vr.screen_distance << "\n"
      << "screen_height = " << vr.screen_height << "     # cm above / below eye level\n"
      << "depth = " << vr.depth << "         # 3D depth, % of true infinity\n"
      << "render_scale = " << vr.scale << "    # 0 = auto\n\n"
      << "[general]\n"
      << "last_game = " << last_game << "\n\n"
      << "[paths]\n"
      << "rom_dir = " << rom_dir << "\n";
    for (const auto& [id, g] : per_game)
        f << "\n[game." << id << "]\n"
          << "depth = " << g.depth << "\n"
          << "hud = " << g.hud << "\n"
          << "popout = " << g.popout << "\n";
    return true;
}

} // namespace vp
