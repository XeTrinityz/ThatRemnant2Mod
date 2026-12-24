#include "pages/pages.h"

#include <algorithm>
#include <array>
#include <vector>

#include "game/items.h"
#include "game/markers.h"
#include "game/pictures.h"
#include "game/world.h"
#include "pages/common.h"
#include "xt/ui/markers.h"

namespace trm::pages
{
    namespace
    {
        enum Category
        {
            Places,
            Finds,
            Materials,
            Events,
        };
        enum State
        {
            New,
            Visited,
            Owned,
            NotOwned,
        };

        constexpr std::string_view EventStart = "Quest_Event_";
        constexpr std::string_view InjectableStart = "Quest_Injectable_";

        // The injectable's own name, without the kind of place it was made for.
        std::string EventName(std::string_view className)
        {
            className.remove_prefix(InjectableStart.size());
            constexpr std::array<std::string_view, 14> Hosts{"BurningCity_", "GoldenHall_", "FaeCity_", "Sewer_", "Halls_", "Underworld_", "Overload_",
                "SecurityDrone_", "Towers_", "Tower_", "Crypt_", "Islands_", "Island_", "Ziggurat_"};
            for (const auto host : Hosts)
                if (className.starts_with(host) && className != std::string(host) + "DLC_C")
                {
                    className.remove_prefix(host.size());
                    break;
                }
            if (className == "BlackandWhite_C")
                return "Black and White";
            auto name = game::Words(className);
            if (name.ends_with(" DLC"))
                name.resize(name.size() - 4);
            return name;
        }

        // What an event leaves for the player, by the item's class. Most are named after it.
        std::string ItemOf(const world::Event& event)
        {
            auto name = event.className.substr(EventStart.size());
            if (name.starts_with("TraitBook") || name.starts_with("Traitbook"))
                return "Material_TomeOfKnowledge_C";
            if (name.ends_with("_Simulacrum_C"))
                return "Material_Simulacrum_C";
            if (name == "ThaenLeaf_C")
                return "Material_ThaenLeaf_C";
            return name;
        }

        // The lands in the order a player meets them.
        int LandRank(const std::string& land)
        {
            constexpr std::array<std::string_view, 6> Order{"Ward 13", "Losomn", "N'Erud", "Yaesha", "Labyrinth", "Root Earth"};
            return static_cast<int>(std::ranges::find(Order, land) - Order.begin());
        }

        void Refill(Browser* browser)
        {
            const auto carried = items::Carried();
            std::vector<xt::browse::Entry> entries;
            const auto where = [](const world::Zone& zone) { return zone.land.empty() ? zone.name : zone.land + ", " + zone.name; };
            for (const auto& zone : world::Zones())
            {
                xt::browse::Entry entry;
                entry.key = static_cast<uint64_t>(zone.id) + 1;
                entry.name = zone.name;
                entry.detail = zone.sort;
                entry.group = zone.land.empty() ? "Elsewhere" : zone.land;
                entry.category = Places;
                entry.state = zone.visited ? Visited : New;
                entries.push_back(std::move(entry));
            }
            for (const auto& event : world::Events())
            {
                const auto zone = world::Find(event.zone);
                if (!zone)
                    continue;
                xt::browse::Entry entry;
                entry.key = event.key;
                entry.detail = zone->name;
                entry.group = event.land;
                entry.about = "Where: " + where(*zone);
                if (event.className.starts_with(InjectableStart))
                {
                    entry.name = EventName(event.className);
                    entry.category = Events;
                }
                else
                {
                    const auto className = ItemOf(event);
                    const bool material = className.starts_with("Material_");
                    entry.category = material ? Materials : Finds;
                    if (const auto item = items::Named(className))
                    {
                        entry.name = item->name;
                        pictures::Share(event.key, item->key);
                        entry.about += "\n" + item->about;
                        if (!material)
                            entry.state = carried.contains(item->className) ? Owned : NotOwned;
                    }
                    else
                        entry.name = game::Words(className.substr(className.find('_') + 1));
                }
                entries.push_back(std::move(entry));
            }
            std::ranges::stable_sort(entries, {}, [](const xt::browse::Entry& entry) { return LandRank(entry.group); });
            browser->Set(std::move(entries));
        }

        const world::Zone* ZoneOf(const xt::browse::Entry& entry)
        {
            if (entry.category == Places)
                return world::Find(static_cast<int>(entry.key) - 1);
            const auto& events = world::Events();
            const auto event = std::ranges::find(events, entry.key, &world::Event::key);
            return event == events.end() ? nullptr : world::Find(event->zone);
        }

        void AddRolled(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("world.rolled.list", "This World", "What your campaign or adventure rolled");
            browser->categories = {{"Places", "map-pin", "cyan"}, {"Rings and Amulets", "ring", "amber"}, {"Tomes and Simulacrums", "book", "purple"},
                {"Events", "star", "rose"}};
            browser->art = &pictures::Art;
            browser->states = {"New Place", "Been There", "Owned", "Missing"};
            browser->primary.label = "Travel There";
            browser->primary.help = "Loads the place it's in";
            browser->primary.run = [](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
                const auto zone = ZoneOf(entry);
                if (!zone)
                    return {"That isn't in this world", true};
                return world::TravelTo(*zone) ? xt::browse::Outcome{"Off to " + zone->name} : xt::browse::Outcome{"The game won't travel now", true};
            };
            browser->wait = NeedsGame();
            browser->block = []() -> std::string { return game::Joined() ? "Only the host can use this" : ""; };
            catalog::AddBrowser(page, "This World", browser);
            ticker::WhileMenuOpen([browser, pace = Pace(1000)]() mutable {
                if (browser->Listed() && game::HasSave() && pace.Due())
                    Refill(browser);
            });
        }

        void AddMarkers(catalog::Page& page)
        {
            auto& tab = catalog::AddTab(page, "Markers");
            const auto kind = [](const std::string& key, const char* label, const char* help, float range) {
                const std::string id = "world.markers." + key;
                markers::Rows rows;
                rows.shown = catalog::Make<Toggle>(id, label, help);
                LockView(*rows.shown);
                rows.range = catalog::Make<Slider>(id + "range", "Range", "How far away they show", 10.0f, 500.0f, 10.0f, range, "m");
                rows.style = xt::markers::ShowRow(id + "style");
                rows.shown->options.push_back(rows.range);
                rows.shown->options.push_back(rows.style);
                return rows;
            };
            auto enemies = kind("enemies", "Enemies", "Through walls, with their health", 100);
            auto friends = kind("friends", "Friends", "Everyone in your session, and who's down", 500);
            const auto health = [](markers::Rows& rows, const char* id) {
                rows.health = catalog::Make<Toggle>(id, "Health", "What each one has left", true);
                rows.shown->options.push_back(rows.health);
            };
            health(enemies, "world.markers.enemieshealth");
            health(friends, "world.markers.friendshealth");
            const auto people = kind("people", "People", "Anyone you can talk to", 200);
            const auto gear = kind("gear", "Gear and Key Items", "Rings, books, keys and the like", 300);
            const auto supplies = kind("supplies", "Supplies", "Materials, ammo and consumables", 100);
            const auto chests = kind("chests", "Chests", "The ones you haven't opened", 200);
            const auto stones = kind("stones", "World Stones", "Checkpoints", 500);
            const auto exits = kind("exits", "Doors to Other Places", "With the name of where they lead", 500);
            catalog::Add(tab, "Characters", {enemies.shown, people.shown, friends.shown}).Look("skull", "rose");
            catalog::Add(tab, "Things to Find", {gear.shown, supplies.shown, chests.shown}).Look("search", "emerald");
            catalog::Add(tab, "Places", {stones.shown, exits.shown}).Look("map-pin", "cyan");
            xt::markers::AddRows(tab, "world.look");
            markers::Use({enemies, people, friends, gear, supplies, chests, stones, exits});
        }

        Slider* EnemySpeed()
        {
            auto* row = catalog::Make<Slider>("world.enemies.speed", "Enemy Speed", "At 0 they stand still", 0.0f, 200.0f, 10.0f, 100.0f, "%");
            Lock(*row);
            row->tick = [row] {
                const auto offset = reflect::Offset("Actor", "CustomTimeDilation");
                // An actor that stands still completely never ends what it was doing.
                constexpr float Still = 0.0001f;
                for (const auto enemy : markers::Enemies())
                    if (offset)
                        track::Write<float>(row, enemy, *offset, std::max(row->Value() / 100, Still));
            };
            return row;
        }

        Button* KillNearby()
        {
            auto* row = JobButton("world.enemies.kill", "Kill Nearby Enemies", "Everything hostile within 50 m", [] {
                PostJob([] {
                    const auto me = game::Pawn();
                    const auto here = game::Where(me);
                    const auto library = game::Defaults("CombatUtil");
                    constexpr double Near = 5000;
                    int killed = 0;
                    for (const auto enemy : markers::Enemies())
                    {
                        const auto at = game::Where(enemy);
                        if (!here || !at || std::hypot(at->X - here->X, at->Y - here->Y, at->Z - here->Z) > Near)
                            continue;
                        game::Call(library, "ApplyDamage", [&](game::Params& params) {
                            return params.Set("CauseActor", me) && params.Set("TargetActor", enemy) && params.Set("Damage", 1e7f) &&
                                   params.Set("DamageScalar", 1.0f);
                        });
                        ++killed;
                    }
                    if (!killed)
                        return Alert(L"No enemies nearby");
                    Tell(std::format(L"Hit {}", killed));
                });
            });
            Lock(*row);
            return row;
        }

        Choice* Difficulty()
        {
            auto* row = catalog::Make<Choice>("world.enemies.difficulty", "Difficulty", "Without starting your world over",
                std::vector<std::string>{"The World's Own", "Survivor", "Veteran", "Nightmare", "Apocalypse"});
            Lock(*row);
            const auto set = [](int to) {
                const auto scaling = game::Return<ue::UObject*>(game::Defaults("DifficultyScalingComponent"), "GetDifficultyScalingComponent",
                    [](game::Params& params) { return params.Set<ue::UObject*>("WorldContextObject", engine::World()); }).value_or(nullptr);
                if (scaling && game::Return<int32_t>(scaling, "GetDifficulty").value_or(to) != to)
                    game::Call(scaling, "SetDifficulty", [to](game::Params& params) { return params.Set("NewDifficulty", static_cast<int32_t>(to)); });
            };
            row->tick = [row, set] {
                if (const int wanted = row->Index())
                    set(wanted);
            };
            // Every quest keeps the difficulty the world was made with, and that's the one in the save.
            row->restore = [set] {
                for (const auto quest : game::Assets("RemnantQuest"))
                    if (const auto own = game::Read<int32_t>(quest, "RemnantQuest", "Difficulty").value_or(0))
                        return set(own);
            };
            return row;
        }

        Slider* GameSpeed()
        {
            auto* row = catalog::Make<Slider>("world.time.speed", "Game Speed", "Everything, you too", 10.0f, 300.0f, 10.0f, 100.0f, "%");
            Lock(*row);
            const auto set = [](float speed) {
                const auto library = game::Defaults("GameplayStatics");
                const auto world = engine::World();
                const auto now = game::Return<float>(library, "GetGlobalTimeDilation",
                    [world](game::Params& params) { return params.Set<ue::UObject*>("WorldContextObject", world); });
                if (now && *now != speed)
                    game::Call(library, "SetGlobalTimeDilation", [&](game::Params& params) {
                        return params.Set<ue::UObject*>("WorldContextObject", world) && params.Set("TimeDilation", speed);
                    });
            };
            row->tick = [row, set] { set(row->Value() / 100); };
            row->restore = [set] { set(1); };
            return row;
        }

        Toggle* WholeMap()
        {
            auto* row = catalog::Make<Toggle>("world.map.whole", "Show Whole Map", "Lifts the fog from where you are");
            LockView(*row);
            const auto fog = [](bool on) {
                for (const auto map : game::Assets("ExplorableMinimapManager"))
                    if (game::Return<bool>(map, "IsFogOfWarEnabled").value_or(on) != on)
                        game::Call(map, "EnableFogOfWar", [on](game::Params& params) { return params.Set("bEnable", on); });
            };
            row->tick = [fog, pace = Pace(500)]() mutable {
                if (pace.Due())
                    fog(false);
            };
            row->restore = [fog] { fog(true); };
            return row;
        }
    }

    void AddWorld()
    {
        auto& page = catalog::AddPage("World", "globe");
        AddRolled(page);
        auto& tab = catalog::AddTab(page, "General");
        catalog::Add(tab, "Enemies", {Difficulty(), EnemySpeed(), KillNearby()}).Look("skull", "rose");
        catalog::Add(tab, "Time", {GameSpeed()}).Look("clock", "blue");
        catalog::Add(tab, "Map", {WholeMap()}).Look("map", "cyan");
        AddMarkers(page);
    }
}
