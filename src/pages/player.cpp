#include "pages/pages.h"

#include <cmath>

#include "game/players.h"
#include "pages/common.h"

namespace trm::pages
{
    namespace
    {
        ue::UObject* Part(const char* property)
        {
            return game::Read<ue::UObject*>(game::Pawn(), "Character_Master_Player_C", property).value_or(nullptr);
        }

        // Fills one of the player's pools, like stamina, to its top.
        bool Fill(const char* pool)
        {
            const auto part = Part(pool);
            const auto at = reflect::Offset("VitalityComponent", "Value");
            const auto most = part ? game::Return<float>(part, "GetValueMax") : std::nullopt;
            if (!at || !most)
                return false;
            if (ue::Read<float>(part, static_cast<size_t>(*at)) < *most)
                *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(part) + *at) = *most;
            return true;
        }

        Toggle* PoolToggle(const char* id, const char* label, const char* help, const char* pool)
        {
            auto* row = catalog::Make<Toggle>(id, label, help);
            Lock(*row);
            row->tick = [pool] { Fill(pool); };
            return row;
        }

        Button* RefillButton(const char* id, const char* label, const char* help, std::initializer_list<const char*> what)
        {
            auto* row = JobButton(id, label, help, [what = std::vector<const char*>(what)] {
                PostJob([what] {
                    if (std::string_view(what.front()) == "Health")
                        players::StandUp(game::Pawn());
                    if (!players::Replenish(game::Pawn(), what))
                        Alert(L"Not in this game version. Check for an update");
                });
            });
            Lock(*row);
            return row;
        }

        Toggle* Unseen()
        {
            auto* row = catalog::Make<Toggle>("player.survival.unseen", "Ignored by Enemies", "They forget you and leave you alone");
            Lock(*row);
            const auto set = [](bool seen) {
                const auto me = game::Pawn();
                if (me && game::Return<bool>(me, "GetIsTargetable").value_or(seen) != seen)
                    game::Call(me, "SetIsTargetable", [seen](game::Params& params) { return params.Set("Targetable", seen); });
            };
            row->tick = [set] { set(false); };
            row->restore = [set] { set(true); };
            return row;
        }

        // Moves the player along the camera with the game's own movement input, so it works on keys and sticks alike.
        Toggle* Fly()
        {
            auto* row = catalog::Make<Toggle>("player.movement.fly", "Noclip", "Where you look, through walls");
            auto* speed = catalog::Make<Slider>("player.movement.flyspeed", "Noclip Speed", "Metres a second", 2.0f, 60.0f, 2.0f, 14.0f, " m/s");
            row->options.push_back(speed);
            row->saved = false;
            Lock(*row);
            // Engine.EMovementMode.
            enum : uint8_t
            {
                Falling = 3,
                Flying = 5,
            };
            const auto mode = [](uint8_t to) {
                game::Call(game::Movement(), "SetMovementMode", [to](game::Params& params) { return params.Set("NewMovementMode", to); });
            };
            const auto solid = [](bool on) {
                game::Call(game::Pawn(), "SetActorEnableCollision", [on](game::Params& params) { return params.Set("bNewActorEnableCollision", on); });
            };
            row->tick = [row, speed, mode, solid] {
                const auto me = game::Pawn();
                const auto movement = game::Movement();
                const auto way = game::Return<ue::FVector>(me, "GetLastMovementInputVector");
                const auto look = game::Return<ue::FRotator>(me, "GetControlRotation");
                const auto now = game::Read<uint8_t>(movement, "CharacterMovementComponent", "MovementMode");
                const auto velocity = reflect::Offset("MovementComponent", "Velocity");
                const auto braking = reflect::Offset("CharacterMovementComponent", "BrakingDecelerationFlying");
                const auto top = reflect::Offset("CharacterMovementComponent", "MaxFlySpeed");
                if (!way || !look || !now || !velocity || !braking || !top)
                    return;
                if (*now != Flying)
                {
                    mode(Flying);
                    solid(false);
                }
                const float most = speed->Value() * 100;
                track::Write<float>(row, movement, *top, most);
                track::Write<float>(row, movement, *braking, 100000.0f);
                constexpr double Radians = 0.017453292519943295;
                const double yaw = look->Yaw * Radians, pitch = look->Pitch * Radians;
                const double ahead = way->X * std::cos(yaw) + way->Y * std::sin(yaw);
                const double aside = way->Y * std::cos(yaw) - way->X * std::sin(yaw);
                const ue::FVector to{(std::cos(yaw) * std::cos(pitch) * ahead - std::sin(yaw) * aside) * most,
                    (std::sin(yaw) * std::cos(pitch) * ahead + std::cos(yaw) * aside) * most, std::sin(pitch) * ahead * most};
                *reinterpret_cast<ue::FVector*>(reinterpret_cast<uint8_t*>(movement) + *velocity) = to;
            };
            row->restore = [mode, solid] {
                solid(true);
                mode(Falling);
            };
            return row;
        }
    }

    void AddPlayer()
    {
        auto& page = catalog::AddPage("Player", "user");
        auto& tab = catalog::AddTab(page, "Survival");

        auto* god = catalog::Make<Toggle>("player.survival.god", "Invincibility", "Nothing hurts you");
        Lock(*god);
        god->tick = [pace = Pace(250)]() mutable {
            if (!pace.Due())
                return;
            // Being down only ends when that health runs out, and this would keep it from running out.
            players::StandUp(game::Pawn());
            players::Protect(game::Pawn(), true);
        };
        god->restore = [] { players::Protect(game::Pawn(), false); };

        // The game has a flag to switch cooldowns off, but nothing in the shipped game reads it.
        auto* cooldowns = catalog::Make<Toggle>("player.survival.cooldowns", "No Cooldowns", "Use skills again right away");
        Lock(*cooldowns);
        cooldowns->tick = [pace = Pace(500)]() mutable {
            if (!pace.Due())
                return;
            if (players::CoolingDown(game::Pawn()))
                players::Replenish(game::Pawn(), {"Cooldowns"});
            players::FillSummons(game::Pawn());
        };
        auto* power = catalog::Make<Toggle>("player.survival.mods", "Infinite Mod Power", "Use weapon mods again right away");
        Lock(*power);
        power->tick = [pace = Pace(500)]() mutable {
            if (pace.Due() && players::ModsShort(game::Pawn()) && !players::ModRunning(game::Pawn()))
                players::Replenish(game::Pawn(), {"ModPower"});
        };

        catalog::Add(tab, "Survival",
            {god, PoolToggle("player.survival.stamina", "Infinite Stamina", "Running and dodging cost nothing", "Stamina"),
                PoolToggle("player.survival.relic", "Infinite Relic Charges", "Your relic never runs out", "DragonHearts"), cooldowns, power, Unseen()})
            .Look("shield", "rose");

        catalog::Add(tab, "Refill",
            {RefillButton("player.refill.all", "Refill Everything", "Like resting, but nothing respawns",
                 {"Health", "Ammo", "DragonHearts", "Cooldowns", "ModPower"}),
                RefillButton("player.refill.health", "Health", "To full, and back up if you're down", {"Health"}),
                RefillButton("player.refill.relic", "Relic Charges", "To full", {"DragonHearts"}),
                RefillButton("player.refill.ammo", "Ammo", "Every gun you carry", {"Ammo"}),
                RefillButton("player.refill.mods", "Mod Power", "Every mod you have on", {"ModPower"}),
                RefillButton("player.refill.skills", "Skills", "Ends their cooldowns", {"Cooldowns"})})
            .Look("heart", "emerald");

        catalog::Add(tab, "Movement",
            {StatSlider("player.movement.speed", "Move Speed", "Walking and running", "MoveSpeedMod", 0, 100, 5),
                StatSlider("player.movement.aim", "Aiming Speed", "Walking while you aim", "AimMoveSpeedMod", 0, 100, 5), Fly()})
            .Look("footsteps", "cyan");
    }
}
