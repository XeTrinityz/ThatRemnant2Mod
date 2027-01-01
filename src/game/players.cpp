#include "game/players.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <set>
#include <string>

#include "xt/unreal/engine.h"
#include "game/game.h"
#include "game/traits.h"
#include "xt/core/log.h"

namespace trm::players
{
    namespace
    {
        std::atomic<int> friends = 0;

        std::vector<ue::UObject*> States()
        {
            const auto session = game::Read<ue::UObject*>(engine::World(), "World", "GameState").value_or(nullptr);
            auto states = game::List<ue::UObject*>(session, "GameStateBase", "PlayerArray");
            std::erase(states, nullptr);
            return states;
        }

        std::string StateName(ue::UObject* state)
        {
            const auto name = game::Read<ue::FString>(state, "PlayerState", "PlayerNamePrivate");
            return name ? game::Utf8(*name) : std::string{};
        }

        ue::UObject* Protection()
        {
            static engine::Weak loaded;
            if (!loaded.Get())
                loaded = engine::MakeWeak(game::LoadBlueprint("/Game/_Core/Blueprints/Actions/Action_Invulnerable"));
            return loaded.Get();
        }
    }

    void Update()
    {
        friends = game::HasSave() ? std::max(0, static_cast<int>(States().size()) - 1) : 0;
    }

    int Friends()
    {
        return friends;
    }

    std::vector<Player> All()
    {
        std::vector<Player> all;
        const auto mine = game::Read<ue::UObject*>(game::Controller(), "Controller", "PlayerState").value_or(nullptr);
        for (const auto state : States())
        {
            Player player;
            player.key = reinterpret_cast<uint64_t>(state);
            player.name = StateName(state);
            player.me = state == mine;
            player.host = game::Return<bool>(state, "IsHost").value_or(false);
            player.ping = game::Return<float>(state, "GetPingInMilliseconds").value_or(0);
            const auto pawn = game::Return<ue::UObject*>(state, "GetPawn").value_or(nullptr);
            if (game::Return<bool>(state, "IsTraveling").value_or(false))
                player.state = State::Travelling;
            else if (!pawn || !game::Return<bool>(pawn, "IsAlive").value_or(false))
                player.state = State::Dead;
            else
            {
                player.pawn = pawn;
                player.state = Down(pawn) ? State::Down : State::Fine;
            }
            all.push_back(std::move(player));
        }
        return all;
    }

    std::string NameOf(ue::UObject* pawn)
    {
        const auto state = game::Read<ue::UObject*>(pawn, "Pawn", "PlayerState").value_or(nullptr);
        return state ? StateName(state) : std::string{};
    }

    std::vector<std::string> Archetypes(ue::UObject* pawn)
    {
        auto learned = traits::All(pawn);
        std::erase_if(learned, [](const traits::Learned& one) { return !one.type || one.slot < 0 || !engine::Name(one.type).starts_with("Archetype_"); });
        std::ranges::sort(learned, {}, &traits::Learned::slot);
        std::vector<std::string> names;
        for (const auto& one : learned)
            names.push_back(std::format("{} {}", game::Words(engine::Name(one.type).substr(sizeof("Archetype_") - 1)), one.level));
        return names;
    }

    bool Down(ue::UObject* pawn)
    {
        // The main menu has a pawn too, a plain one.
        const auto type = engine::FindClass("Character_Master_Player_C");
        return pawn && type && engine::IsA(pawn, type) && game::Return<bool>(pawn, "IsWounded").value_or(false);
    }

    void StandUp(ue::UObject* pawn)
    {
        if (Down(pawn))
            game::Call(game::Read<ue::UObject*>(pawn, "Character_Master_Player_C", "Wounded").value_or(nullptr), "Revive",
                [](game::Params& params) { return params.Set("HealthMultiplier", 1.0f) && params.Set("SelfRevive", true); });
    }

    bool BringBack(const Player& player)
    {
        game::Call(game::GameMode(), "RespawnDeadPlayersNearLivingPlayers", [](game::Params& params) { return params.Set("RetryDelay", 1.0f); });
        const auto controller = game::Return<ue::UObject*>(reinterpret_cast<ue::UObject*>(player.key), "GetPlayerController").value_or(nullptr);
        return game::Read<bool>(controller, "RemnantPlayerController", "Respawning").value_or(false);
    }

    bool Protect(ue::UObject* pawn, bool on)
    {
        const auto type = Protection();
        const auto actions = game::Read<ue::UObject*>(pawn, "CharacterGunfire", "ActionComp").value_or(nullptr);
        if (!type || !actions)
            return false;
        const bool running = game::Return<bool>(actions, "IsActionTypeRunning", [type](game::Params& params) {
            return params.Set<ue::UObject*>("ActionBP", type);
        }).value_or(on);
        if (running == on)
            return true;
        if (on)
            return game::Call(actions, "DoAction", [&](game::Params& params) {
                return params.Set<ue::UObject*>("Action", type) && params.Set<ue::UObject*>("Cause", pawn) &&
                       params.Set<ue::UObject*>("Target", pawn);
            });
        return game::Call(actions, "StopActionByType", [type](game::Params& params) { return params.Set<ue::UObject*>("ActionBP", type); });
    }

    bool Replenish(ue::UObject* pawn, const std::vector<const char*>& what)
    {
        return game::Call(pawn, "ReplenishResources", [&what](game::Params& params) {
            for (const auto name : what)
                if (!params.Set(name, true))
                    return false;
            return true;
        });
    }

    bool ModRunning(ue::UObject* pawn)
    {
        for (const auto gun : game::Assets("RemnantRangedWeapon"))
            if (game::Read<ue::UObject*>(gun, "Actor", "Owner").value_or(nullptr) == pawn && game::Return<bool>(gun, "IsModActive").value_or(false))
                return true;
        return false;
    }

    bool CoolingDown(ue::UObject* pawn)
    {
        return std::ranges::any_of(game::Assets("Skill_C"), [pawn](ue::UObject* skill) {
            if (game::Read<ue::UObject*>(skill, "Actor", "Owner").value_or(nullptr) != pawn)
                return false;
            if (game::Read<bool>(skill, "Useable_Cooldown_Base_C", "HasActiveCooldown").value_or(false))
                return true;
            // A cooldown that ends before the skill spends its charge leaves it empty with nothing running to fill it.
            // A refill asks CanAddCharge too, so this doesn't keep refilling a skill that won't take one.
            const auto charges = game::Read<int32_t>(skill, "Skill_C", "Charges"), most = game::Read<int32_t>(skill, "Skill_C", "MaxCharges");
            return charges && most && *charges < *most && game::Return<bool>(skill, "CanAddCharge", {}, "Valid").value_or(false);
        });
    }

    void FillSummons(ue::UObject* pawn)
    {
        const auto offset = reflect::Offset("Skill_C", "Charges");
        for (const auto skill : offset ? game::Assets("Skill_C") : std::vector<ue::UObject*>{})
        {
            const auto name = engine::Name(reinterpret_cast<ue::UObject*>(ue::ClassOf(skill)));
            if (!name.starts_with("Skill_Summon") || !name.ends_with("Minion_C") ||
                game::Read<ue::UObject*>(skill, "Actor", "Owner").value_or(nullptr) != pawn)
                continue;
            auto& charges = *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(skill) + *offset);
            const int32_t before = charges, most = game::Read<int32_t>(skill, "Skill_C", "MaxCharges").value_or(0);
            if (before >= most)
                continue;
            game::Call(skill, "AddCharge");
            const int32_t added = charges;
            if (added <= before)
            {
                charges = most;
                game::Call(skill, "OnRep_Charges");
            }
            static std::set<std::string> logged;
            if (logged.insert(name).second)
                log::Info("{} charges {} of {}, {} after AddCharge, {} now", name, before, most, added, charges);
        }
    }

    bool ModsShort(ue::UObject* pawn)
    {
        return std::ranges::any_of(game::Assets("RemnantRangedWeapon"), [pawn](ue::UObject* gun) {
            if (game::Read<ue::UObject*>(gun, "Actor", "Owner").value_or(nullptr) != pawn)
                return false;
            const auto mod = game::Return<ue::UObject*>(gun, "GetWeaponMod").value_or(nullptr);
            const auto most = mod ? game::Return<int32_t>(mod, "GetMaxCharges") : std::nullopt;
            return most && game::Return<uint8_t>(gun, "GetCharges").value_or(0) < *most;
        });
    }

    bool PoolsShort(ue::UObject* pawn)
    {
        return std::ranges::any_of(std::array{"HandGunAmmo", "LongGunAmmo", "SpecialAmmo", "HeavyWeaponAmmo", "DragonHearts"}, [pawn](const char* name) {
            const auto pool = game::Read<ue::UObject*>(pawn, "Character_Master_Player_C", name).value_or(nullptr);
            const auto most = pool ? game::Return<float>(pool, "GetValueMax") : std::nullopt;
            return most && game::Read<float>(pool, "VitalityComponent", "Value").value_or(*most) < *most;
        });
    }

    std::optional<ue::FVector> Feet(ue::UObject* pawn)
    {
        auto at = game::Where(pawn);
        const auto capsule = game::Read<ue::UObject*>(pawn, "Character", "CapsuleComponent").value_or(nullptr);
        const auto half = game::Read<float>(capsule, "CapsuleComponent", "CapsuleHalfHeight");
        if (!at || !half)
            return std::nullopt;
        at->Z -= *half;
        return at;
    }

    bool Move(ue::UObject* pawn, ue::FVector to, bool beside)
    {
        const auto capsule = game::Read<ue::UObject*>(pawn, "Character", "CapsuleComponent").value_or(nullptr);
        const auto half = game::Read<float>(capsule, "CapsuleComponent", "CapsuleHalfHeight");
        const auto facing = game::Return<ue::FRotator>(pawn, "K2_GetActorRotation");
        if (!half || !facing)
            return false;
        const auto go = [&](const ue::FVector& at) {
            return game::Return<bool>(pawn, "K2_TeleportTo",
                [&](game::Params& params) { return params.Set("DestLocation", at) && params.Set("DestRotation", *facing); })
                .value_or(false);
        };
        // The game nudges a landing out of a wall, but not far enough out of a big chest or stone.
        constexpr double Beside = 150;
        constexpr double Turn = 0.785398163;
        to.Z += *half;
        if (!beside && go(to))
            return true;
        for (int i = 0; i < 8; ++i)
            if (go({to.X + std::cos(i * Turn) * Beside, to.Y + std::sin(i * Turn) * Beside, to.Z + 20}))
                return true;
        // Players walk through each other, so the same spot is fine when nothing around it is.
        return beside && go(to);
    }
}
