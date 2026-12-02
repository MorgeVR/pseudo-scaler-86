// Drives the VR core without a headset: menus by key presses, the
// controllers simulated, eye pictures saved as side-by-side PNGs.
//   vr_sim <rom_dir> <out_dir> [game_id]
#include <algorithm>
#include <cstdint>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>

#include "frontend/config.h"
#include "vr/vr_app.h"

using namespace vp;
using namespace vp::vr;

static void save_sbs(VrApp& app, const std::string& path)
{
    static uint64_t serial = 0;
    Image l, r;
    for (int i = 0; i < 200 && !app.take_frame(serial, l, r); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    Image out;
    out.resize(l.w * 2, l.h);
    for (int y = 0; y < l.h; ++y) {          // images come bottom row first
        std::copy(l.row(l.h - 1 - y), l.row(l.h - 1 - y) + l.w, out.row(y));
        std::copy(r.row(r.h - 1 - y), r.row(r.h - 1 - y) + r.w, out.row(y) + l.w);
    }
    write_png(path, out);
    std::printf("%s %dx%d\n", path.c_str(), out.w, out.h);
}

int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    const std::string out = argv[2];
    const std::string want = argc > 3 ? argv[3] : "chasehq";
    Config cfg;
    Platform pf;
    pf.name = "sim";
    pf.rom_dir = argv[1];
    pf.data_dir = out;
    pf.auto_scale = 2;
    VrApp app(cfg, pf, out + "/ps86.ini");
    ControllerState cs;
    cs.hand[0].active = cs.hand[1].active = true;
    auto hands = [&](float deg) {
        const float a = deg * 3.14159265f / 180.0f;
        cs.hand[0].grip.position = {-0.18f * std::cos(a), 1.0f + 0.18f * std::sin(a), -0.4f};
        cs.hand[1].grip.position = {0.18f * std::cos(a), 1.0f - 0.18f * std::sin(a), -0.4f};
    };
    hands(0);
    app.set_controllers(cs, {0, 0, -1});
    app.start();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    save_sbs(app, out + "/1_picker.png");
    // pick the game: walk down the list until its title shows... simply press
    // Down n times where n = its index among the available games
    int idx = 0;
    {
        int i = 0;
        for (auto& g : game_registry()) {
            FILE* f = std::fopen((std::string(argv[1]) + "/" + g.id + ".zip").c_str(), "rb");
            if (!f) continue;
            std::fclose(f);
            if (want == g.id) idx = i;
            ++i;
        }
    }
    for (int i = 0; i < idx; ++i) app.push_key(MenuKey::Down);
    app.push_key(MenuKey::Enter);
    auto run_for = [&](double sec, auto&& per_step) {
        const auto t0 = std::chrono::steady_clock::now();
        for (;;) {
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (t >= sec) break;
            per_step(t);
            app.set_controllers(cs, {0, 0, -1});
            std::this_thread::sleep_for(std::chrono::milliseconds(14));
        }
    };
    // coin + start
    run_for(6.0, [&](double t) {
        cs.hand[0].button_lower = (t > 2.0 && t < 2.2);  // X = coin
        cs.hand[0].button_upper = (t > 3.0 && t < 3.2) || (t > 4.5 && t < 4.7);  // Y = start
    });
    // drive: full throttle, wheel turned right 40 deg
    run_for(14.0, [&](double t) {
        cs.hand[1].trigger = 1.0f;
        hands(t > 8.0 ? 40.0f : 0.0f);
        cs.hand[0].button_upper = (t > 1.0 && t < 1.2) || (t > 3.0 && t < 3.2);
    });
    save_sbs(app, out + "/2_driving.png");
    float h[2];
    app.haptics(h);
    std::printf("haptics %.2f %.2f, speed %.0f km/h\n", h[0], h[1], app.feedback().speed_kmh);
    // the menu (left menu button), then the controls page
    cs.hand[0].menu = true; app.set_controllers(cs, {0, 0, -1});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    cs.hand[0].menu = false; app.set_controllers(cs, {0, 0, -1});
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    save_sbs(app, out + "/3_menu.png");
    for (int i = 0; i < 7; ++i) app.push_key(MenuKey::Down);
    app.push_key(MenuKey::Enter);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    save_sbs(app, out + "/4_controls.png");
    app.stop();
    return 0;
}
