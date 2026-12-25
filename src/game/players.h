#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "xt/unreal/ue.h"
#include "trm.h"

// Everyone in the session, and what the host can do for one of them. All but Friends runs on the game thread.
namespace trm::players
{
    enum class State
    {
        Fine,
        Down,
        Dead,
        Travelling,
    };

    struct Player
    {
        uint64_t key = 0;
        std::string name;
        State state = State::Fine;
        // Null while they're dead or travelling.
        ue::UObject* pawn = nullptr;
        bool me = false;
        bool host = false;
        float ping = 0;
    };

    void Update();

    // How many others are here. For row locks on the render thread.
    int Friends();

    std::vector<Player> All();
    std::string NameOf(ue::UObject* pawn);
    // The archetypes someone wears with their levels, like "Medic 3".
    std::vector<std::string> Archetypes(ue::UObject* pawn);

    bool Down(ue::UObject* pawn);
    // Gets someone back up when they're down. Filling health on its own leaves them lying there.
    void StandUp(ue::UObject* pawn);
    // Brings someone dead back beside you, without a rest at a World Stone. The game does it for everyone who's dead at
    // once, and leaves out anyone it won't bring back now.
    bool BringBack(const Player& player);
    // The game's GodMode function is empty in the shipped game. This is the effect it uses in scenes.
    bool Protect(ue::UObject* pawn, bool on);
    // The resources are named by the parameters of the game's own function, like "Ammo".
    bool Replenish(ue::UObject* pawn, const std::vector<const char*>& what);
    // Filling the power up also ends a mod that's running.
    bool ModRunning(ue::UObject* pawn);
    // Whether there's anything to refill. The game redraws its menus after every refill, so a row that keeps something
    // full asks these first.
    bool CoolingDown(ue::UObject* pawn);
    // Gives the skills that summon a creature their charges back. They don't cool down while it's alive.
    void FillSummons(ue::UObject* pawn);
    bool ModsShort(ue::UObject* pawn);
    bool PoolsShort(ue::UObject* pawn);
    // Puts someone's feet at a spot, or right beside it when there's no room or `beside` asks for it.
    bool Move(ue::UObject* pawn, ue::FVector to, bool beside = false);
    // Where someone's feet are.
    std::optional<ue::FVector> Feet(ue::UObject* pawn);
}
