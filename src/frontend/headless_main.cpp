// Pseudo Scaler 86 - headless runner for testing and regression checks.
//
//   ps86-headless --game chasehq --rom chasehq.zip --frames 1200 --dump 60 --out frames
//                   [--scale 2] [--stereo 1] [--depth 10] [--popout 50] [--hud 30]
//                   [--coin 300] [--start 360] [--accel 400-900] [--steer -0.5@500-600]
//
// Writes PNG frames and prints CPU / game state every second of game time.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"
#include "game.h"
#include "games/chasehq.h"
#include "video/stereo.h"

using namespace vp;

struct Range { int a = -1, b = -1; float v = 1.0f; bool in(int f) const { return f >= a && f <= b; } };

static Range parse_range(const char* s)
{
    // forms: "N" (single frame + 10), "A-B", "V@A-B"
    Range r;
    const char* at = std::strchr(s, '@');
    if (at) { r.v = float(std::atof(s)); s = at + 1; }
    const char* dash = std::strchr(s, '-');
    r.a = std::atoi(s);
    r.b = dash ? std::atoi(dash + 1) : r.a + 10;
    return r;
}

int main(int argc, char** argv)
{
    std::string game_id, rom, out = "frames";
    int frames = 600, dump = 60, scale = 1;
    stereo::Settings st;
    std::vector<Range> coin, start, accel, steer, brake, turbo, test, sticky, fire;
    bool verbose = false;
    std::vector<int> sprite_dumps, road_dumps;
    bool gear_high = false;
    bool bench = false; // render every frame without writing files
    int fb_log = 0;         // print force feedback signals every N frames
    std::string ram_trace;  // file: main RAM after every frame (for RAM searches)
    FILE* ram_fp = nullptr;
    std::string wav_path, save_path, load_path;
    int save_at = -1, first_frame = 0;
    std::vector<int16_t> audio;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--game") game_id = next();
        else if (a == "--rom") rom = next();
        else if (a == "--frames") frames = std::atoi(next());
        else if (a == "--dump") dump = std::atoi(next());
        else if (a == "--out") out = next();
        else if (a == "--scale") scale = std::atoi(next());
        else if (a == "--stereo") st.mode = stereo::Mode(std::atoi(next()));
        else if (a == "--depth") st.depth = std::atoi(next());
        else if (a == "--popout") st.popout = std::atoi(next());
        else if (a == "--hud") st.hud = std::atoi(next());
        else if (a == "--coin") coin.push_back(parse_range(next()));
        else if (a == "--start") start.push_back(parse_range(next()));
        else if (a == "--accel") accel.push_back(parse_range(next()));
        else if (a == "--brake") brake.push_back(parse_range(next()));
        else if (a == "--turbo") turbo.push_back(parse_range(next()));
        else if (a == "--steer") steer.push_back(parse_range(next()));
        else if (a == "--test") test.push_back(parse_range(next()));
        else if (a == "--stick-y") sticky.push_back(parse_range(next()));
        else if (a == "--fire") fire.push_back(parse_range(next()));
        else if (a == "--sprites") sprite_dumps.push_back(std::atoi(next()));
        else if (a == "--road") road_dumps.push_back(std::atoi(next()));
        else if (a == "--high-gear") gear_high = true;
        else if (a == "--bench") bench = true;
        else if (a == "--ram-trace") ram_trace = next();
        else if (a == "--fb-log") fb_log = std::atoi(next());
        else if (a == "--wav") wav_path = next();
        else if (a == "--save-at") { save_at = std::atoi(next()); save_path = next(); }
        else if (a == "--load") { load_path = next(); first_frame = std::atoi(next()); }
        else if (a == "-v") verbose = true;
        else { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
    }
    if (verbose) log_level() = LogLevel::Debug;
    if (game_id.empty() && !rom.empty()) {
        // infer the game from the zip name (e.g. .../contcirc.zip)
        std::string base = std::filesystem::path(rom).stem().string();
        for (auto& e : game_registry()) {
            if (base == e.id) game_id = e.id;
            if (e.alt_zips && game_id.empty()) {
                std::istringstream ss(e.alt_zips);
                for (std::string n; ss >> n;) if (n == base) game_id = e.id;
            }
        }
    }
    if (game_id.empty()) game_id = "chasehq";
    if (rom.empty()) rom = game_id + ".zip";

    auto game = create_game(game_id);
    if (!game) { VP_ERROR("unknown game %s", game_id.c_str()); return 1; }
    std::string err;
    if (!game->load(rom, err)) { VP_ERROR("%s", err.c_str()); return 1; }
    std::filesystem::create_directories(out);
    VP_INFO("%s: running %d frames, stereo %s", game->info().title.c_str(), frames, stereo::mode_name(st.mode));

    auto* chq = dynamic_cast<ChaseHQ*>(game.get());
    Image left, right, packed;
    auto any = [](const std::vector<Range>& v, int f) { for (auto& r : v) if (r.in(f)) return &r; return (const Range*)nullptr; };

    if (!load_path.empty()) {
        FILE* fp = std::fopen(load_path.c_str(), "rb");
        std::vector<uint8_t> st_data;
        if (fp) { int c; while ((c = std::fgetc(fp)) != EOF) st_data.push_back(uint8_t(c)); std::fclose(fp); }
        if (!game->load_state(st_data)) { VP_ERROR("could not load state %s", load_path.c_str()); return 1; }
        VP_INFO("loaded state %s (%zu bytes), continuing from frame %d", load_path.c_str(), st_data.size(), first_frame);
    }
    for (int f = first_frame; f < frames; ++f) {
        Inputs in;
        in.coin1 = any(coin, f) != nullptr;
        in.start1 = any(start, f) != nullptr;
        in.accel = any(accel, f) ? 1.0f : 0.0f;
        in.brake = any(brake, f) ? 1.0f : 0.0f;
        in.turbo = any(turbo, f) != nullptr;
        in.test = any(test, f) != nullptr;
        if (auto r = any(steer, f)) in.steer = r->v;
        in.gear_high = gear_high;
        if (auto r = any(sticky, f)) in.stick_y = r->v;
        in.fire = any(fire, f) != nullptr;
        game->run_frame(in);
        if (fb_log > 0 && (f + 1) % fb_log == 0) {
            game->begin_render(st);
            const Feedback fb = game->feedback();
            std::printf("fb %5d speed %6.1f/%3.0f road %d curve %+.3f lateral %+.3f rumble %.2f\n", f + 1, fb.speed_kmh, fb.top_kmh,
                        fb.road ? 1 : 0, fb.curve, fb.lateral, fb.rumble);
        }
        if (!ram_trace.empty()) {
            if (!ram_fp) {
                ram_fp = std::fopen(ram_trace.c_str(), "wb");
                // header: one line per region (name base size endian), then raw frames
                FILE* hf = std::fopen((ram_trace + ".txt").c_str(), "w");
                for (const auto& r : game->debug_ram())
                    std::fprintf(hf, "%s %x %zu %d\n", r.name, r.base, r.size, r.big_endian ? 1 : 0);
                std::fclose(hf);
            }
            for (const auto& r : game->debug_ram()) std::fwrite(r.data, 1, r.size, ram_fp);
        }
        if (f + 1 == save_at) {
            const auto st_data = game->save_state();
            FILE* fp = std::fopen(save_path.c_str(), "wb");
            if (fp) { std::fwrite(st_data.data(), 1, st_data.size(), fp); std::fclose(fp); }
            VP_INFO("saved state at frame %d (%zu bytes)", f + 1, st_data.size());
        }
        if (!wav_path.empty()) game->take_audio(audio);
        else { static std::vector<int16_t> discard; discard.clear(); game->take_audio(discard); }

        for (int sd : sprite_dumps)
            if (sd == f + 1) { std::printf("sprites at frame %d:\n", f + 1); game->dump_sprites(stdout); }
        for (int rd : road_dumps)
            if (rd == f + 1) { game->begin_render(st); std::printf("road at frame %d:\n", f + 1); game->dump_road(stdout); }
        if (bench) {
            game->begin_render(st);
            RenderOptions o;
            o.scale = scale;
            o.eye = stereo::make_eye(st, -1);
            if (st.enabled()) {
                RenderOptions o2 = o;
                o2.eye = stereo::make_eye(st, +1);
                std::thread t([&] { game->render(o2, right); });
                game->render(o, left);
                t.join();
                stereo::compose(st.mode, left, right, packed);
            } else {
                game->render(o, left);
            }
        }
        const bool want_dump = dump > 0 && (f % dump == dump - 1);
        if (want_dump) {
            game->begin_render(st);
            char path[512];
            if (st.enabled()) {
                RenderOptions o;
                o.scale = scale;
                o.eye = stereo::make_eye(st, -1);
                game->render(o, left);
                o.eye = stereo::make_eye(st, +1);
                game->render(o, right);
                stereo::compose(st.mode, left, right, packed);
                std::snprintf(path, sizeof path, "%s/f%05d_3d.png", out.c_str(), f + 1);
                write_png(path, packed);
            } else {
                RenderOptions o;
                o.scale = scale;
                game->render(o, left);
                std::snprintf(path, sizeof path, "%s/f%05d.png", out.c_str(), f + 1);
                write_png(path, left);
            }
        }
        if (chq && (f % 60 == 59 || want_dump)) {
            auto s = chq->stats();
            if (verbose) std::printf("   z80: ym_writes=%llu nmis=%llu comm_reads=%llu timer_fires=%llu irq_rises=%llu\n", (unsigned long long)s.snd.ym_writes,
                                     (unsigned long long)s.snd.nmis, (unsigned long long)s.snd.comm_reads,
                                     (unsigned long long)s.snd.timer_fires, (unsigned long long)s.snd.irq_rises);
            std::printf("frame %5d  pcA=%06x pcB=%06x pcZ=%04x B=%s game_active=%04x sprites=%3d snd=%u last=%02x  %s\n",
                        f + 1, s.pc_a, s.pc_b, s.pc_z80, s.cpu_b_running ? "run " : "held", s.game_active, s.sprites_used,
                        s.sound_commands, s.last_sound_command, want_dump ? game->stereo_debug().c_str() : "");
        }
    }
    if (!wav_path.empty()) {
        const int rate = game->audio_sample_rate();
        FILE* w = std::fopen(wav_path.c_str(), "wb");
        if (w) {
            const uint32_t data_bytes = uint32_t(audio.size() * 2);
            auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, w); };
            auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, w); };
            std::fwrite("RIFF", 1, 4, w); u32(36 + data_bytes); std::fwrite("WAVEfmt ", 1, 8, w);
            u32(16); u16(1); u16(2); u32(uint32_t(rate)); u32(uint32_t(rate) * 4); u16(4); u16(16);
            std::fwrite("data", 1, 4, w); u32(data_bytes);
            std::fwrite(audio.data(), 2, audio.size(), w);
            std::fclose(w);
            VP_INFO("wrote %s (%zu samples at %d Hz)", wav_path.c_str(), audio.size() / 2, rate);
        }
    }
    if (ram_fp) std::fclose(ram_fp);
    return 0;
}
