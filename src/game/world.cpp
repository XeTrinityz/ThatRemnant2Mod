#include "game/world.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <unordered_map>
#include <utility>
#include <windows.h>

#include "game/game.h"
#include "xt/core/log.h"
#include "xt/unreal/engine.h"

namespace trm::world
{
    namespace
    {
        constexpr ULONGLONG LookAgain = 3000;

        // Remnant.EZoneLinkType.
        enum : uint8_t
        {
            Door,
            Checkpoint,
            Stone,
        };

        // Remnant.ZoneLinkInfo.
        struct Link
        {
            ue::UObject* actor;
            int32_t zone;
            ue::FName name;
            ue::FName map;
            ue::FName category;
            uint8_t looks[0x4C];
            uint8_t type;
            bool active;
            bool mainPath;
            bool disabled;
            bool respawn;
            bool used;
            int32_t tile;
            ue::FName toZone;
            ue::FName toLink;
        };
        static_assert(sizeof(Link) == 0x90 && offsetof(Link, type) == 0x70 && offsetof(Link, toZone) == 0x7C);

        // What the game calls its worlds, and what the player knows them as.
        constexpr std::array<std::pair<std::string_view, std::string_view>, 7> Lands{{
            {"Fae", "Losomn"},
            {"Jungle", "Yaesha"},
            {"Nerud", "N'Erud"},
            {"RootEarth", "Root Earth"},
            {"Root", "Root Earth"},
            {"Labyrinth", "Labyrinth"},
            {"City", "Ward 13"},
        }};
        constexpr std::array<std::pair<std::string_view, std::string_view>, 4> Sorts{{
            {"Quest_Boss_", "World Boss"},
            {"Quest_Miniboss_", "Boss"},
            {"Quest_SideD_", "Side Dungeon"},
            {"Quest_OverworldPOI_", "Point of Interest"},
        }};

        std::vector<Zone> zones;
        std::vector<Event> events;
        ULONGLONG lookedAt = 0;

        std::string LandOf(ue::UObject* quest)
        {
            const auto text = game::Read<ue::FString>(quest, "RemnantQuest", "BiomeName");
            const auto name = text ? game::Utf8(*text) : std::string{};
            const auto land = std::ranges::find(Lands, name, &std::pair<std::string_view, std::string_view>::first);
            return land == Lands.end() ? name : std::string(land->second);
        }

        // Lower is a better place to arrive at. A door set as disabled leads nowhere.
        int Rank(const Link& link)
        {
            if (link.disabled)
                return 9;
            if (link.type == Stone)
                return 0;
            if (link.type == Checkpoint)
                return 1;
            return link.respawn ? 2 : 3;
        }

        void Look()
        {
            const ULONGLONG now = GetTickCount64();
            if (now - lookedAt < LookAgain)
                return;
            lookedAt = now;
            zones.clear();
            events.clear();

            struct Quest
            {
                std::string className;
                std::string land;
                int zone;
            };
            std::unordered_map<int, Quest> quests;
            for (const auto object : game::Assets("RemnantQuest"))
            {
                const auto id = game::Read<int32_t>(object, "RemnantQuest", "ID").value_or(-1);
                const auto zone = game::Read<int32_t>(object, "RemnantQuest", "ZoneID").value_or(-1);
                Quest quest{game::ClassName(object), LandOf(object), zone};
                if (zone >= 0 && (quest.className.starts_with("Quest_Event_") || quest.className.starts_with("Quest_Injectable_")))
                    events.push_back({static_cast<uint64_t>(id) + 1'000'000, quest.className, quest.land, zone,
                        game::Return<bool>(object, "IsQuestComplete").value_or(false)});
                quests.emplace(id, std::move(quest));
            }

            for (const auto object : game::Assets("ZoneActor"))
            {
                Zone zone;
                zone.id = game::Read<int32_t>(object, "ZoneActor", "ID").value_or(-1);
                zone.name = NameOf(object);
                if (zone.id < 0 || zone.name.empty())
                    continue;
                if (const auto quest = quests.find(game::Read<int32_t>(object, "ZoneActor", "QuestID").value_or(-1)); quest != quests.end())
                {
                    zone.land = quest->second.land;
                    for (const auto& [start, sort] : Sorts)
                        if (quest->second.className.starts_with(start))
                            zone.sort = sort;
                }
                const auto links = game::List<Link>(object, "ZoneActor", "ZoneLinks");
                if (const auto best = std::ranges::min_element(links, {}, &Rank); best != links.end() && Rank(*best) < 9)
                {
                    zone.arrival = best->name;
                    zone.reachable = true;
                }
                zone.visited = std::ranges::any_of(links, [](const Link& link) { return link.used || (link.active && link.type == Stone); });
                zones.push_back(std::move(zone));
            }
        }
    }

    std::string NameOf(ue::UObject* zone)
    {
        struct Known
        {
            engine::Weak zone;
            std::string name;
        };
        // Reading a text leaves a few bytes behind, so each is only read once.
        static std::unordered_map<const void*, Known> known;
        auto& entry = known[zone];
        if (zone && entry.zone.Get() != zone)
        {
            const auto label = game::Read<ue::FText>(zone, "ZoneActor", "Label");
            entry = {engine::MakeWeak(zone), label ? game::TextString(*label) : std::string{}};
        }
        return entry.name;
    }

    const std::vector<Zone>& Zones()
    {
        Look();
        return zones;
    }

    const std::vector<Event>& Events()
    {
        Look();
        return events;
    }

    const Zone* Find(int id)
    {
        const auto it = std::ranges::find(zones, id, &Zone::id);
        return it == zones.end() ? nullptr : &*it;
    }

    bool TravelTo(const Zone& zone)
    {
        const auto mode = game::GameMode();
        const auto me = game::Pawn();
        constexpr uint8_t Idle = 0;
        if (!mode || !me || !zone.reachable || game::Read<uint8_t>(game::Controller(), "RemnantPlayerController", "TravelState").value_or(Idle) != Idle)
            return false;
        log::Info("travel to {} by {}", zone.name, engine::Name(zone.arrival));
        return game::Call(mode, "TravelToZone", [&](game::Params& params) {
            return params.Set("DestZoneID", static_cast<int32_t>(zone.id)) && params.Set("DestLink", zone.arrival) &&
                   params.Set<ue::UObject*>("Source", me) && params.Set("bForce", true);
        });
    }
}
