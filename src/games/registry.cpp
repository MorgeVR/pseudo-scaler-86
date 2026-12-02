// Pseudo Scaler 86 - the list of game modules.
#include <vector>
#include <string>
#include <memory>
#include "game.h"
#include "games/buggyboy.h"
#include "games/chasehq.h"
#include "games/contcirc.h"
#include "games/nightstr.h"
#include "games/taitoz_ext.h"
#include "games/topspeed.h"
#include "games/tx1.h"
#include "games/segas32.h"
#include "games/finallap.h"
#include "games/hotchase.h"
#include "games/polepos.h"
#include "games/wecleman.h"

namespace vp {

template <class T> static std::unique_ptr<Game> make() { return std::make_unique<T>(); }

const std::vector<GameEntry>& game_registry()
{
    static const std::vector<GameEntry> reg = {
        {"chasehq", "Chase H.Q. (World)", &make<ChaseHQ>},
        {"contcirc", "Continental Circus (World)", &make<ContCirc>},
        {"nightstr", "Night Striker (World)", &make<NightStr>},
        {"topspeed", "Top Speed (World)", [] { return std::unique_ptr<Game>(std::make_unique<TopSpeed>(false)); }},
        {"fullthrl", "Full Throttle (Japan)", [] { return std::unique_ptr<Game>(std::make_unique<TopSpeed>(true)); }},
        {"buggyboy", "Buggy Boy (3 screens)", [] { return std::unique_ptr<Game>(std::make_unique<BuggyBoy>(false)); }},
        {"buggyboyjr", "Buggy Boy Junior (1 screen)", [] { return std::unique_ptr<Game>(std::make_unique<BuggyBoy>(true)); }},
        {"tx1", "TX-1 (3 screens)", &make<TX1>, "tx1jc tx1jb tx1a"},
        {"sci", "Special Criminal Investigation (World)", [] { return std::unique_ptr<Game>(std::make_unique<TaitoZExt>(TZGame::SCI)); }},
        {"enforce", "Enforce (Japan)", [] { return std::unique_ptr<Game>(std::make_unique<TaitoZExt>(TZGame::Enforce)); }},
        {"aquajack", "Aqua Jack (World)", [] { return std::unique_ptr<Game>(std::make_unique<TaitoZExt>(TZGame::AquaJack)); }},
        {"dblaxle", "Double Axle (US)", [] { return std::unique_ptr<Game>(std::make_unique<TaitoZExt>(TZGame::DblAxle)); }},
        {"racingb", "Racing Beat (World)", [] { return std::unique_ptr<Game>(std::make_unique<TaitoZExt>(TZGame::RacingB)); }},
        {"wecleman", "WEC Le Mans 24", &make<WecLeMans>, "weclemana"},
        {"hotchase", "Hot Chase", &make<HotChase>},
        {"polepos", "Pole Position (Japan)", [] { return std::unique_ptr<Game>(std::make_unique<PolePos>(false)); }, "poleposj"},
        {"polepos2a", "Pole Position II (Atari)", [] { return std::unique_ptr<Game>(std::make_unique<PolePos>(true)); }, "polepos2"},
        {"finallap", "Final Lap (Rev E)", [] { return std::unique_ptr<Game>(std::make_unique<FinalLap>(1)); }},
        {"finalap2", "Final Lap 2", [] { return std::unique_ptr<Game>(std::make_unique<FinalLap>(2)); }},
        {"finalap3", "Final Lap 3 (World, Rev C)", [] { return std::unique_ptr<Game>(std::make_unique<FinalLap>(3)); }},
        {"f1en", "F1 Exhaust Note (World, Rev A)", [] { return std::unique_ptr<Game>(std::make_unique<Sega32>(S32Title::F1en)); }},
        {"f1lap", "F1 Super Lap (World)", [] { return std::unique_ptr<Game>(std::make_unique<Sega32>(S32Title::F1Lap)); }},
        {"radm", "Rad Mobile (World)", [] { return std::unique_ptr<Game>(std::make_unique<Sega32>(S32Title::RadMobile)); }},
        {"radr", "Rad Rally (World)", [] { return std::unique_ptr<Game>(std::make_unique<Sega32>(S32Title::RadRally)); }},
        {"slipstrm", "Slip Stream (Brazil 950515)", [] { return std::unique_ptr<Game>(std::make_unique<Sega32>(S32Title::SlipStream)); }},
    };
    return reg;
}

std::unique_ptr<Game> create_game(const std::string& id)
{
    for (auto& e : game_registry())
        if (id == e.id) return e.create();
    return nullptr;
}

} // namespace vp
