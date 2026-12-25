#include "start.h"

#include <stop_token>
#include <windows.h>

#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"
#include "features/track.h"
#include "game/game.h"
#include "game/markers.h"
#include "game/players.h"
#include "game/pictures.h"
#include "game/saves.h"
#include "game/stats.h"
#include "xt/core/log.h"

namespace trm::start
{
    void Start()
    {
        saves::PutBack();
        // The kit can't ask a start to give up, so the engine's own wait of 60 seconds is the limit.
        if (engine::Init(std::stop_token{}))
            gamethread::Init();
    }

    void Stop()
    {
        engine::RestoreNatives();
        gamethread::Shutdown();
    }

    void Refresh(bool)
    {
        game::Refresh();
        players::Update();
        stats::Update();
        markers::Update();
        saves::Update();
        pictures::Update();
    }

    void Stopped(const xt::Feature* feature)
    {
        track::Restore(feature);
    }

    void Second()
    {
        track::Prune();
    }
}
