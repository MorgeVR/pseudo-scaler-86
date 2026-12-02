#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <mutex>
#include <thread>
#include "vr/vr_app.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <sstream>

#include "core/log.h"
#include "frontend/audio_out.h"
#include "frontend/menu.h"
#include "frontend/osd.h"
#include "frontend/paint.h"
#include "vr/vr_steering.h"

namespace fs = std::filesystem;

namespace vp::vr {

namespace {

struct IRect { int x = 0, y = 0, w = 0, h = 0; };

// stick direction with auto-repeat, for the menus
struct Repeat {
    int dir = 0;
    float t = 0.0f;
    // returns the direction to act on this frame (0: none)
    int step(int d, float dt)
    {
        if (d == 0) { dir = 0; return 0; }
        if (d != dir) { dir = d; t = 0.45f; return d; }
        t -= dt;
        if (t <= 0.0f) { t = 0.12f; return d; }
        return 0;
    }
};

struct Edge {
    bool prev = false;
    bool operator()(bool now) { const bool e = now && !prev; prev = now; return e; }
};

std::string upper(std::string s)
{
    for (auto& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

struct VrApp::State {
    std::unique_ptr<Game> game;
    GameInfo gi;
    std::string game_id;
    stereo::Settings stereo_defaults;
    Menu menu;
    Osd osd;
    Steering steering;
    AudioResampler resampler;
    std::vector<int16_t> audio_in, audio_out;
    Image eye[2];
    double acc = 0.0;
    float ramp = 0.0f;
    double flat_time = 1.0;
    int state_slot = 0;
    bool gear_high = false;
    bool in_controls = false;       // the Controls page is open
    bool picker = false;            // the game list is showing
    std::string no_roms;            // folder to tell the player about
    // controller edges
    Edge e_menu, e_a, e_b, e_trig, e_rgrip, e_lgrip, e_bgear;
    Repeat rep_x, rep_y;
    bool trig_armed = true;         // right trigger released since the menu opened
    // vibration
    float speed_hist[32] = {};
    int hist_pos = 0;
    float crash = 0.0f, jolt = 0.0f, offroad = 0.0f;
    double last_input_t = 1e9;
    float last_steer = 0.0f;
    int last_scale = 4;
    bool dirty = true;              // the picture must be redrawn (menu changes)
    int pending_gear = 0;
};

VrApp::VrApp(Config& cfg, Platform platform, std::string config_path)
    : cfg_(cfg), pf_(std::move(platform)), config_path_(std::move(config_path)), st_(new State)
{
    st_->stereo_defaults = cfg_.stereo;
}

VrApp::~VrApp() { stop(); }

void VrApp::start()
{
    stop_ = false;
    worker_ = std::thread([this] { run(); });
}

void VrApp::stop()
{
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

// ------------------------------------------------------------------ headset thread side

void VrApp::set_controllers(const ControllerState& cs, Vec3 screen_forward)
{
    std::lock_guard<std::mutex> l(mu_);
    cs_ = cs;
    forward_ = screen_forward;
}

void VrApp::set_external(const ExternalInput& e)
{
    std::lock_guard<std::mutex> l(mu_);
    const int pending = ext_.gear_event;
    ext_ = e;
    if (e.gear_event == 0) ext_.gear_event = pending;
}

void VrApp::push_key(MenuKey k)
{
    std::lock_guard<std::mutex> l(mu_);
    keys_.push_back(k);
}

void VrApp::set_focus(bool focused)
{
    std::lock_guard<std::mutex> l(mu_);
    focused_ = focused;
}

bool VrApp::take_frame(uint64_t& serial, Image& left, Image& right)
{
    std::lock_guard<std::mutex> l(mu_);
    if (out_serial_ == serial || out_[0].w == 0) return false;
    serial = out_serial_;
    left = out_[0];
    right = out_[1];
    return true;
}

ScreenGeometry VrApp::screen() const
{
    std::lock_guard<std::mutex> l(mu_);
    ScreenGeometry g;
    g.width = float(cfg_.vr.screen_width) / 100.0f;
    g.distance = float(cfg_.vr.screen_distance) / 100.0f;
    g.height = float(cfg_.vr.screen_height) / 100.0f;
    g.aspect = (st_->game && st_->gi.aspect > 0) ? float(st_->gi.aspect) : 4.0f / 3.0f;
    return g;
}

bool VrApp::take_recenter()
{
    std::lock_guard<std::mutex> l(mu_);
    const bool r = recenter_;
    recenter_ = false;
    return r;
}

void VrApp::haptics(float out[2]) const
{
    std::lock_guard<std::mutex> l(mu_);
    out[0] = haptic_[0];
    out[1] = haptic_[1];
}

Feedback VrApp::feedback() const
{
    std::lock_guard<std::mutex> l(mu_);
    return fb_;
}

// ------------------------------------------------------------------ worker

std::string VrApp::find_rom(const std::string& id) const
{
    std::vector<std::string> names{id};
    for (auto& g : game_registry())
        if (id == g.id && g.alt_zips) {
            std::istringstream ss(g.alt_zips);
            for (std::string n; ss >> n;) names.push_back(n);
        }
    for (const std::string& dir : {pf_.rom_dir, pf_.extra_rom_dir}) {
        if (dir.empty()) continue;
        for (const std::string& n : names) {
            std::error_code ec;
            if (fs::exists(dir + "/" + n + ".zip", ec)) return dir + "/" + n + ".zip";
        }
    }
    return {};
}

void VrApp::save_config()
{
    if (!config_path_.empty()) cfg_.save(config_path_);
}

float VrApp::separation_px(float ipd) const
{
    // On the virtual screen a picture point seen with a separation of one
    // IPD is at infinity; 'depth' sets how much of that the far layers get.
    const int nw = st_->game ? std::max(1, st_->gi.native_width) : 320;
    const float px_m = (float(cfg_.vr.screen_width) / 100.0f) / float(nw);
    return float(cfg_.vr.depth) / 100.0f * ipd / std::max(px_m, 1e-4f);
}

void VrApp::open_picker()
{
    State& s = *st_;
    s.picker = true;
    s.in_controls = false;
    std::vector<MenuItem> m;
    std::vector<const GameEntry*> avail;
    for (auto& g : game_registry())
        if (!find_rom(g.id).empty()) avail.push_back(&g);
    if (avail.empty()) {
        s.no_roms = pf_.rom_dir;
        m.push_back({"No game ROMs found", {}, {}, {}});
        m.push_back({"Copy your MAME ROM zips to:", {}, {}, {}, true});
        // the path in pieces that fit the menu
        std::string p = pf_.rom_dir;
        while (!p.empty()) {
            size_t n = std::min<size_t>(p.size(), 40);
            if (n < p.size()) { const size_t sl = p.rfind('/', n); if (sl != std::string::npos && sl > 10) n = sl + 1; }
            m.push_back({"  " + p.substr(0, n), {}, {}, {}});
            p = p.substr(n);
        }
        if (!pf_.extra_rom_dir.empty()) {
            m.push_back({"or:", {}, {}, {}});
            m.push_back({"  " + pf_.extra_rom_dir, {}, {}, {}});
        }
        m.push_back({"Look again", {}, {}, [this] { open_picker(); }, true});
    } else {
        int sel = 0;
        for (size_t i = 0; i < avail.size(); ++i) {
            const std::string id = avail[i]->id;
            if (id == cfg_.last_game) sel = int(i);
            m.push_back({avail[i]->title, {}, {}, [this, id] { load_game(id); }});
        }
        s.menu.select(sel);
    }
    m.push_back({"Controls & screen...", {}, {}, [this] { open_controls(); }, true});
    if (pf_.can_quit) m.push_back({"Quit", {}, {}, [this] { quit_ = true; }});
    const int keep = avail.empty() ? 0 : -1;
    s.menu.show(std::move(m), false, "PSEUDO SCALER 86 - CHOOSE A GAME");
    if (keep >= 0) s.menu.select(int(s.menu.size()) - (pf_.can_quit ? 3 : 2));   // "Look again"
    s.dirty = true;
}

void VrApp::open_controls()
{
    State& s = *st_;
    s.in_controls = true;
    VrConfig& v = cfg_.vr;
    auto step = [](int& x, int d, int lo, int hi, int st) { x = std::clamp(x + d * st, lo, hi); };
    auto pct = [](int x) { return std::to_string(x) + "%"; };
    static const char* modes[] = {"Two-hand wheel", "One-hand tilt", "Thumbstick"};
    std::vector<MenuItem> m;
    auto back = [this] { st_->in_controls = false; if (st_->game) open_menu(); else open_picker(); };
    m.push_back({"Back", {}, {}, back});
    m.push_back({"Steering", [&v] { return std::string(modes[std::clamp(v.steering, 0, 2)]); },
                 [&v](int d) { v.steering = (v.steering + d + 3) % 3; }, {}, true});
    m.push_back({"Wheel lock (lock to lock)", [&v] { return std::to_string(v.lock) + " deg"; }, [&v, step](int d) { step(v.lock, d, 90, 900, 30); }, {}});
    m.push_back({"Tilt range (one hand)", [&v] { return std::to_string(v.tilt) + " deg"; }, [&v, step](int d) { step(v.tilt, d, 30, 180, 10); }, {}});
    m.push_back({"Steering hand (one hand)", [&v] { return std::string(v.left_hand ? "Left" : "Right"); }, [&v](int) { v.left_hand = !v.left_hand; }, {}});
    m.push_back({"Smoothing", [&v, pct] { return pct(v.smoothing); }, [&v, step](int d) { step(v.smoothing, d, 0, 100, 10); }, {}});
    m.push_back({"Dead zone", [&v, pct] { return pct(v.deadzone); }, [&v, step](int d) { step(v.deadzone, d, 0, 20, 1); }, {}});
    m.push_back({"Steering now", [this] {
        char b[48];
        if (cfg_.vr.steering == 2) std::snprintf(b, sizeof b, "%+.0f%%", st_->last_steer * 100.0f);
        else std::snprintf(b, sizeof b, "%+.0f deg  %+.0f%%", st_->steering.angle_deg(), st_->last_steer * 100.0f);
        return std::string(b);
    }, {}, {}});
    m.push_back({"Straighten wheel (hold it level, A)", {}, {}, [this] { st_->steering.recenter(); st_->osd.show("Steering centred"); }});
    m.push_back({"Vibration", [&v, pct] { return pct(v.haptics); }, [&v, step](int d) { step(v.haptics, d, 0, 100, 10); }, {}, true});
    m.push_back({"Screen width", [&v] { char b[32]; std::snprintf(b, sizeof b, "%.2f m", v.screen_width / 100.0); return std::string(b); },
                 [&v, step](int d) { step(v.screen_width, d, 50, 2000, 25); }, {}, true});
    m.push_back({"Screen distance", [&v] { char b[32]; std::snprintf(b, sizeof b, "%.2f m", v.screen_distance / 100.0); return std::string(b); },
                 [&v, step](int d) { step(v.screen_distance, d, 50, 2000, 25); }, {}});
    m.push_back({"Screen height", [&v] { char b[32]; std::snprintf(b, sizeof b, "%+.2f m", v.screen_height / 100.0); return std::string(b); },
                 [&v, step](int d) { step(v.screen_height, d, -300, 300, 10); }, {}});
    m.push_back({"Recenter screen", {}, {}, [this] { std::lock_guard<std::mutex> l(mu_); recenter_ = true; }});
    m.push_back({"Pedals: right trigger / left trigger", {}, {}, {}, true});
    m.push_back({"Gears: right grip up, left grip down, B", {}, {}, {}});
    m.push_back({"A turbo / lights, X coin, Y start", {}, {}, {}});
    m.push_back({"Menu: left menu button", {}, {}, {}});
    m.push_back({"Back", {}, {}, back, true});
    s.menu.show(std::move(m), true, "CONTROLS & SCREEN");
    s.dirty = true;
}

void VrApp::open_menu()
{
    State& s = *st_;
    s.picker = false;
    s.in_controls = false;
    auto remember = [this] {
        cfg_.per_game[st_->gi.id] = Config::GameStereo{cfg_.stereo.depth, cfg_.stereo.hud, cfg_.stereo.popout};
    };
    std::vector<MenuItem> m;
    m.push_back({"Resume", {}, {}, [this] { st_->menu.close(); save_config(); }});
    m.push_back({"3D depth", [this] { return std::to_string(cfg_.vr.depth) + "%"; },
                 [this](int d) { cfg_.vr.depth = std::clamp(cfg_.vr.depth + d * 10, 0, 150); }, {}, true});
    m.push_back({"HUD depth", [this] { return std::to_string(cfg_.stereo.hud) + "%"; },
                 [this, remember](int d) { cfg_.stereo.hud = std::clamp(cfg_.stereo.hud + d * 10, 0, 100); remember(); }, {}});
    m.push_back({"3D pop-out", [this] { return std::to_string(cfg_.stereo.popout) + "%"; },
                 [this, remember](int d) { cfg_.stereo.popout = std::clamp(cfg_.stereo.popout + d * 25, 0, 200); remember(); }, {}});
    m.push_back({"Render scale", [this] { return cfg_.vr.scale ? "x" + std::to_string(cfg_.vr.scale) : "Auto (x" + std::to_string(st_->last_scale) + ")"; },
                 [this](int d) { cfg_.vr.scale = std::clamp(cfg_.vr.scale + d, 0, 6); }, {}});
    m.push_back({"Volume", [this] { return std::to_string(cfg_.volume) + "%"; },
                 [this](int d) { cfg_.volume = std::clamp(cfg_.volume + d * 10, 0, 100); }, {}, true});
    if (s.gi.controls == ControlStyle::Driving)
        m.push_back({"Gear", [this] { return std::string(st_->gear_high ? "High" : "Low"); }, [this](int) { st_->gear_high = !st_->gear_high; }, {}});
    m.push_back({"Controls & screen...", {}, {}, [this] { open_controls(); }, true});
    m.push_back({"Recenter screen and wheel", {}, {}, [this] {
        { std::lock_guard<std::mutex> l(mu_); recenter_ = true; }
        st_->steering.recenter();
        st_->menu.close();
    }});
    m.push_back({"State slot", [this] { return std::to_string(st_->state_slot); }, [this](int d) { st_->state_slot = (st_->state_slot + d + 10) % 10; }, {}, true});
    auto state_path = [this] {
        std::error_code ec;
        fs::create_directories(pf_.data_dir + "/states", ec);
        return pf_.data_dir + "/states/" + st_->gi.id + "_" + std::to_string(st_->state_slot) + ".vps";
    };
    m.push_back({"Save state", {}, {}, [this, state_path] {
        const auto data = st_->game->save_state();
        if (FILE* f = std::fopen(state_path().c_str(), "wb")) {
            std::fwrite(data.data(), 1, data.size(), f);
            std::fclose(f);
            st_->osd.show("Saved state " + std::to_string(st_->state_slot));
        } else st_->osd.show("Could not save");
        st_->menu.close();
    }});
    m.push_back({"Load state", {}, {}, [this, state_path] {
        std::vector<uint8_t> data;
        if (FILE* f = std::fopen(state_path().c_str(), "rb")) {
            for (int c; (c = std::fgetc(f)) != EOF;) data.push_back(uint8_t(c));
            std::fclose(f);
        }
        if (!data.empty() && st_->game->load_state(data)) {
            if (pf_.audio) pf_.audio->clear();
            st_->osd.show("Loaded state " + std::to_string(st_->state_slot));
        } else st_->osd.show("Slot " + std::to_string(st_->state_slot) + " empty");
        st_->menu.close();
    }});
    m.push_back({"Reset game", {}, {}, [this] { st_->game->reset(); st_->osd.show("Reset"); st_->menu.close(); }, true});
    m.push_back({"Back to game selection", {}, {}, [this] { unload_game(); open_picker(); }});
    if (pf_.can_quit) m.push_back({"Quit", {}, {}, [this] { quit_ = true; }});
    s.menu.show(std::move(m), false, upper(s.gi.title));
    if (pf_.audio) pf_.audio->clear();
    s.dirty = true;
}

void VrApp::load_game(const std::string& id)
{
    State& s = *st_;
    const std::string rom = find_rom(id);
    auto g = create_game(id);
    std::string err;
    if (!g || rom.empty() || !g->load(rom, err)) {
        VP_ERROR("%s: %s", id.c_str(), err.c_str());
        s.osd.show(("Could not load " + id + ": " + err).substr(0, 60), 6.0);
        s.dirty = true;
        return;
    }
    s.game = std::move(g);
    s.gi = s.game->info();
    s.game_id = id;
    cfg_.last_game = id;
    // per-game HUD depth / pop-out (as on the desktop)
    s.stereo_defaults = cfg_.stereo;
    auto it = cfg_.per_game.find(s.gi.id);
    if (it != cfg_.per_game.end()) {
        cfg_.stereo.depth = it->second.depth;
        cfg_.stereo.hud = it->second.hud;
        cfg_.stereo.popout = it->second.popout;
    }
    if (pf_.audio && s.game->audio_sample_rate() > 0) {
        pf_.audio->clear();
        s.resampler.configure(s.game->audio_sample_rate(), pf_.audio->rate());
    }
    s.acc = 0.0;
    s.ramp = 0.0f;
    s.gear_high = false;
    s.menu.close();
    s.picker = false;
    s.osd.show(s.gi.title, 3.0);
    {
        std::lock_guard<std::mutex> l(mu_);
        recenter_ = true;
    }
    s.steering.recenter();
    playing_ = true;
    save_config();
    VP_INFO("VR: started %s", id.c_str());
}

void VrApp::unload_game()
{
    State& s = *st_;
    if (!s.game) return;
    cfg_.stereo.depth = s.stereo_defaults.depth;
    cfg_.stereo.hud = s.stereo_defaults.hud;
    cfg_.stereo.popout = s.stereo_defaults.popout;
    s.game.reset();
    s.gi = GameInfo{};
    playing_ = false;
    if (pf_.audio) pf_.audio->clear();
    save_config();
}

void VrApp::handle_key(MenuKey k)
{
    State& s = *st_;
    s.dirty = true;
    if (k == MenuKey::Toggle) {
        if (s.picker) return;
        if (s.menu.open()) { s.menu.close(); save_config(); }
        else open_menu();
        s.trig_armed = false;
        return;
    }
    if (!s.menu.open()) return;
    switch (k) {
    case MenuKey::Up: s.menu.up(); break;
    case MenuKey::Down: s.menu.down(); break;
    case MenuKey::Left: s.menu.left(); break;
    case MenuKey::Right: s.menu.right(); break;
    case MenuKey::Enter: s.menu.enter(); break;
    case MenuKey::Back:
        if (s.in_controls) { s.in_controls = false; if (s.game) open_menu(); else open_picker(); }
        else if (!s.picker) { s.menu.close(); save_config(); }
        break;
    default: break;
    }
}

void VrApp::menu_nav(const ControllerState& cs, float dt)
{
    State& s = *st_;
    const Hand& L = cs.hand[0];
    const Hand& R = cs.hand[1];
    const float sx = std::clamp(L.stick_x + R.stick_x, -1.0f, 1.0f);
    const float sy = std::clamp(L.stick_y + R.stick_y, -1.0f, 1.0f);
    const int dx = sx > 0.6f ? 1 : (sx < -0.6f ? -1 : 0);
    const int dy = sy > 0.6f ? 1 : (sy < -0.6f ? -1 : 0);
    if (const int d = s.rep_y.step(std::abs(sy) > std::abs(sx) ? dy : 0, dt)) handle_key(d > 0 ? MenuKey::Up : MenuKey::Down);
    if (const int d = s.rep_x.step(std::abs(sx) >= std::abs(sy) ? dx : 0, dt)) handle_key(d > 0 ? MenuKey::Right : MenuKey::Left);
    if (s.e_a(R.button_lower || L.button_lower)) handle_key(MenuKey::Enter);
    if (R.trigger < 0.3f) s.trig_armed = true;
    if (s.e_trig(R.trigger > 0.8f) && s.trig_armed) handle_key(MenuKey::Enter);
    if (s.e_b(R.button_upper || L.button_upper)) handle_key(MenuKey::Back);
}

void VrApp::controller_inputs(const ControllerState& cs, float dt, Inputs& in)
{
    State& s = *st_;
    const Hand& L = cs.hand[0];
    const Hand& R = cs.hand[1];
    in = Inputs{};
    Vec3 fwd;
    {
        std::lock_guard<std::mutex> l(mu_);
        fwd = forward_;
    }
    if (s.gi.controls == ControlStyle::Flight) {
        // flight games: the stick of the steering hand flies, triggers fire
        const Hand& h = cfg_.vr.left_hand ? L : R;
        auto dz = [](float v) { return std::fabs(v) < 0.1f ? 0.0f : std::copysign((std::fabs(v) - 0.1f) / 0.9f, v); };
        in.steer = dz(h.stick_x);
        in.stick_y = -dz(h.stick_y);          // push forward: nose down (as the desktop pad)
        if (cfg_.invert_y) in.stick_y = -in.stick_y;
        in.fire = R.trigger > 0.5f;
        in.fire2 = L.trigger > 0.5f;
        in.turbo = R.button_lower || R.button_upper;
    } else {
        in.steer = s.steering.update(cfg_.vr, cs, fwd, dt);
        auto pedal = [](float v) { return v < 0.05f ? 0.0f : std::min(1.0f, (v - 0.05f) / 0.9f); };
        in.accel = pedal(R.trigger);
        in.brake = pedal(L.trigger);
        in.turbo = R.button_lower;
        if (s.e_rgrip(R.squeeze > 0.7f) && !s.gear_high) { s.gear_high = true; s.osd.show("High gear", 1.2); }
        if (s.e_lgrip(L.squeeze > 0.7f) && s.gear_high) { s.gear_high = false; s.osd.show("Low gear", 1.2); }
        if (s.e_bgear(R.button_upper)) { s.gear_high = !s.gear_high; s.osd.show(s.gear_high ? "High gear" : "Low gear", 1.2); }
    }
    in.coin1 = L.button_lower;
    in.start1 = L.button_upper;
    s.last_steer = in.steer;
}

void VrApp::update_haptics(const Feedback& fb, float dt)
{
    State& s = *st_;
    const bool paused = s.menu.open() || !s.game;
    const bool active = s.last_input_t < 30.0;
    const bool known = fb.speed_kmh >= 0.0f && fb.speed_kmh < fb.top_kmh * 1.6f;
    const float speed = known ? std::clamp(fb.speed_kmh / fb.top_kmh, 0.0f, 1.0f) : 0.0f;
    s.speed_hist[s.hist_pos] = speed;
    s.hist_pos = (s.hist_pos + 1) % 32;
    float recent = 0.0f;
    for (float v : s.speed_hist) recent = std::max(recent, v);
    if (known && active && !paused && recent - speed > 0.22f && s.crash < 0.3f) {
        s.crash = 1.0f;
        s.jolt = 1.0f;
        for (float& v : s.speed_hist) v = speed;
    }
    s.crash = std::max(0.0f, s.crash - dt / 0.6f);
    s.jolt = std::max(0.0f, s.jolt - dt / 0.15f);
    const float off_target = (fb.road && active && !paused && std::fabs(fb.lateral) > 1.05f) ? std::min(1.0f, 0.5f + (std::fabs(fb.lateral) - 1.0f)) : 0.0f;
    s.offroad += (off_target - s.offroad) * std::min(1.0f, dt * 10.0f);
    const float moving = std::min(1.0f, speed * 4.0f);
    const float rumble = std::max({s.offroad * moving * 0.7f, s.crash * 0.8f, s.jolt, fb.rumble * 0.7f});
    const float engine = (active && known && !paused) ? 0.04f + 0.08f * speed : 0.0f;
    const float g = float(cfg_.vr.haptics) / 100.0f;
    const float amp = paused ? 0.0f : std::clamp(g * std::max(rumble, engine), 0.0f, 1.0f);
    std::lock_guard<std::mutex> l(mu_);
    haptic_[0] = haptic_[1] = amp;
    fb_ = fb;
}

void VrApp::render_frame(float dt)
{
    State& s = *st_;
    ControllerState cs;
    {
        std::lock_guard<std::mutex> l(mu_);
        cs = cs_;
    }
    int scale;
    if (s.game) {
        const int nw = std::max(1, s.gi.native_width);
        const int fit = std::max(1, 2048 / nw);       // wide multi-screen games: keep the texture size sane
        s.last_scale = std::clamp(std::min(pf_.auto_scale, fit), 1, 6);
        scale = cfg_.vr.scale > 0 ? std::min(cfg_.vr.scale, std::max(1, 4096 / nw)) : s.last_scale;
    } else {
        s.last_scale = scale = std::clamp(pf_.auto_scale, 1, 4);
    }

    float hud_dx[2] = {0.0f, 0.0f};
    if (s.game) {
        stereo::Settings eff = cfg_.stereo;
        eff.mode = stereo::Mode::FullSBS;            // always two eyes in a headset
        s.game->begin_render(eff);
        const bool stereo_on = !s.game->frame_is_flat();
        if (stereo_on) {
            s.flat_time = 0.0;
            s.ramp = std::min(1.0f, s.ramp + dt / 1.2f);
        } else if ((s.flat_time += dt) > 0.5) {
            s.ramp = 0.0f;
        }
        const float strength = s.ramp * s.ramp * (3.0f - 2.0f * s.ramp);
        const float sep = separation_px(cs.ipd) * strength;
        RenderOptions o[2];
        for (int e = 0; e < 2; ++e) {
            o[e].scale = scale;
            o[e].eye = stereo::make_eye(eff, e == 0 ? -1 : +1);
            o[e].eye.separation = sep;
            hud_dx[e] = o[e].eye.shift(o[e].eye.inv_hud) * float(scale);
        }
        std::thread t([&] { s.game->render(o[1], s.eye[1]); });
        s.game->render(o[0], s.eye[0]);
        t.join();
    } else {
        for (auto& e : s.eye) {
            if (e.w != 320 * scale || e.h != 240 * scale) e.resize(320 * scale, 240 * scale);
            std::fill(e.px.begin(), e.px.end(), rgba(6, 8, 18));
        }
    }
    // menu and messages at the HUD's depth
    for (int e = 0; e < 2; ++e) {
        Image& img = s.eye[e];
        const IRect r{0, 0, img.w, img.h};
        s.osd.draw(ImagePainter{img}, r, 1.0f, 1.0f, hud_dx[e]);
        s.menu.draw(ImagePainter{img}, r, 1.0f, 1.0f, hud_dx[e]);
    }
    std::lock_guard<std::mutex> l(mu_);
    for (int e = 0; e < 2; ++e) {
        Image& dst = out_[e];
        const Image& src = s.eye[e];
        if (dst.w != src.w || dst.h != src.h) dst.resize(src.w, src.h);
        if (pf_.flip_y) {
            for (int y = 0; y < src.h; ++y)
                std::copy(src.row(src.h - 1 - y), src.row(src.h - 1 - y) + src.w, dst.row(y));
        } else {
            dst.px = src.px;
        }
    }
    ++out_serial_;
}

void VrApp::run()
{
    State& s = *st_;
    open_picker();
    // a game that was played last starts straight away when it is the only one
    using clock = std::chrono::steady_clock;
    auto last = clock::now();
    double since_render = 1.0;
    while (!stop_) {
        const auto now = clock::now();
        float dt = std::chrono::duration<float>(now - last).count();
        last = now;
        dt = std::min(dt, 0.25f);

        ControllerState cs;
        ExternalInput ext;
        std::deque<MenuKey> keys;
        bool focused;
        Vec3 fwd;
        {
            std::lock_guard<std::mutex> l(mu_);
            cs = cs_;
            fwd = forward_;
            ext = ext_;
            ext_.gear_event = 0;
            keys.swap(keys_);
            focused = focused_;
        }
        for (MenuKey k : keys) handle_key(k);
        if (s.e_menu(cs.hand[0].menu)) handle_key(MenuKey::Toggle);
        const bool menu_open = s.menu.open();
        menu_open_ = menu_open;
        if (menu_open) menu_nav(cs, dt);
        else {
            // keep the edge detectors current while playing
            s.e_a(cs.hand[1].button_lower || cs.hand[0].button_lower);
            s.e_b(cs.hand[1].button_upper || cs.hand[0].button_upper);
            s.e_trig(cs.hand[1].trigger > 0.8f);
        }

        bool new_frame = false;
        if (s.game && !s.menu.open() && focused) {
            Inputs in;
            controller_inputs(cs, dt, in);
            if (ext.present) {
                const Inputs& e = ext.in;
                if (std::fabs(e.steer) > 0.02f) in.steer = e.steer;
                if (std::fabs(e.stick_y) > 0.02f) in.stick_y = e.stick_y;
                in.accel = std::max(in.accel, e.accel);
                in.brake = std::max(in.brake, e.brake);
                in.turbo |= e.turbo; in.coin1 |= e.coin1; in.coin2 |= e.coin2; in.start1 |= e.start1;
                in.service |= e.service; in.test |= e.test; in.fire |= e.fire; in.fire2 |= e.fire2;
            }
            if (ext.gear_event == 2) s.gear_high = !s.gear_high;
            else if (ext.gear_event != 0) s.gear_high = ext.gear_event > 0;
            if (ext.gear_event != 0) s.osd.show(s.gear_high ? "High gear" : "Low gear", 1.2);
            in.gear_high = s.gear_high;
            if (std::fabs(in.steer) > 0.08f || in.accel > 0.1f || in.brake > 0.1f) s.last_input_t = 0.0;
            else s.last_input_t += dt;
            const double frame_time = 1.0 / (s.gi.refresh > 0 ? s.gi.refresh : 60.0);
            s.acc += dt;
            int steps = 0;
            while (s.acc >= frame_time && steps < 4) {
                s.game->run_frame(in);
                s.acc -= frame_time;
                ++steps;
            }
            if (steps == 4) s.acc = 0.0;
            new_frame = steps > 0;
            // sound
            s.audio_in.clear();
            s.game->take_audio(s.audio_in);
            if (pf_.audio && !s.audio_in.empty()) {
                const int target = pf_.audio->rate() * cfg_.latency_ms / 1000;
                int queued = pf_.audio->queued_frames();
                if (queued > target * 4) { pf_.audio->clear(); queued = 0; }
                s.audio_out.clear();
                s.resampler.process(s.audio_in, s.audio_out, queued, target, cfg_.volume / 100.0f);
                pf_.audio->push(s.audio_out.data(), s.audio_out.size() / 2);
            }
        } else {
            s.acc = 0.0;
            if (s.game) { s.audio_in.clear(); s.game->take_audio(s.audio_in); }
            if (pf_.audio && !focused) pf_.audio->clear();
            s.last_steer = s.steering.update(cfg_.vr, cs, fwd, dt);   // keeps "Steering now" live in the menu
        }

        s.osd.tick(dt);
        since_render += dt;
        const bool overlay = s.menu.open() || s.osd.visible();
        if (new_frame || s.dirty || (overlay && since_render >= 1.0 / 30.0)) {
            render_frame(float(since_render));
            update_haptics(s.game ? s.game->feedback() : Feedback{}, float(since_render));
            since_render = 0.0;
            s.dirty = false;
        }
        if (!new_frame) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    unload_game();
    save_config();
}

} // namespace vp::vr
