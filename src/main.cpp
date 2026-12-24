#include <windows.h>

#include "pages/pages.h"
#include "start.h"
#include "xt/entry.h"

XT_MOD({
    .game = "Remnant 2",
    .version = MOD_VERSION,
    .download = "https://www.nexusmods.com/remnant2/mods/269",
    .pages = &trm::pages::Add,
    .loaded = &trm::pages::Loaded,
    .start = &trm::start::Start,
    .stop = &trm::start::Stop,
    .ticks = {
        .refresh = &trm::start::Refresh,
        .stopped = &trm::start::Stopped,
        .second = &trm::start::Second,
    },
});
