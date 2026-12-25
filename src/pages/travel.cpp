#include "pages/pages.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "game/markers.h"
#include "game/players.h"
#include "game/world.h"
#include "pages/common.h"
#include "xt/core/log.h"

namespace trm::pages
{
    namespace
    {
        // The browser's categories. The kinds come first, in their own order.
        constexpr int SpotCategory = static_cast<int>(markers::Kinds);

        // Game thread. Only good in the area it was marked in.
        struct Spot
        {
            engine::Weak area;
            ue::FVector at;
            int number;
        };
        std::vector<Spot> spots;

        ue::UObject* Area()
        {
            return game::Return<ue::UObject*>(game::Controller(), "GetCurrentZone").value_or(nullptr);
        }

        void Refill(Browser* browser)
        {
            std::vector<xt::browse::Entry> entries;
            for (const auto& place : markers::Places())
            {
                xt::browse::Entry entry;
                entry.key = place.key;
                entry.name = place.label;
                entry.category = static_cast<int>(place.kind);
                entry.values[0] = place.metres;
                entries.push_back(std::move(entry));
            }
            const auto me = game::Where(game::Pawn());
            const auto area = Area();
            for (const auto& spot : spots)
                if (me && spot.area.Get() == area)
                {
                    xt::browse::Entry entry;
                    entry.key = static_cast<uint64_t>(spot.number);
                    entry.name = std::format("Spot {}", spot.number);
                    entry.category = SpotCategory;
                    entry.values[0] = static_cast<float>(std::hypot(spot.at.X - me->X, spot.at.Y - me->Y, spot.at.Z - me->Z) / 100);
                    entries.push_back(std::move(entry));
                }
            browser->Set(std::move(entries));
        }

        xt::browse::Outcome Go(const xt::browse::Entry& entry)
        {
            std::optional<ue::FVector> to;
            if (entry.category == SpotCategory)
            {
                const auto spot = std::ranges::find(spots, static_cast<int>(entry.key), &Spot::number);
                if (spot != spots.end() && spot->area.Get() == Area())
                    to = spot->at;
            }
            else
            {
                const auto places = markers::Places();
                if (const auto place = std::ranges::find(places, entry.key, &markers::Place::key); place != places.end())
                    to = place->at;
            }
            if (!to)
                return {"It's gone", true};
            return players::Move(game::Pawn(), *to) ? xt::browse::Outcome{} : xt::browse::Outcome{"No room to land there", true};
        }

        void AddNearby(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("travel.places.list", "Teleport", "Everything worth going to in this area");
            browser->categories = {{"Enemies", "skull", "rose"}, {"People", "user", "emerald"}, {"Friends", "users", "teal"}, {"Gear and Key Items", "ring", "amber"},
                {"Supplies", "backpack", "cyan"}, {"Chests", "chest", "purple"}, {"World Stones", "monolith", "rose"},
                {"Doors", "door", "blue"}, {"My Spots", "map-pin", "amber"}};
            browser->columns = {{"Distance", "", [](float metres) { return Distance(metres); }}};
            browser->primary.label = "Teleport";
            browser->primary.help = "You land beside it";
            browser->primary.run = [browser](const xt::browse::Entry& entry, int) {
                const auto said = Go(entry);
                Refill(browser);
                return said;
            };
            browser->secondary.label = "Forget Spot";
            browser->secondary.help = "Takes it off the list";
            browser->secondary.many = true;
            browser->secondary.run = [browser](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
                std::erase_if(spots, [&entry](const Spot& spot) { return static_cast<uint64_t>(spot.number) == entry.key; });
                Refill(browser);
                return {"Forgotten"};
            };
            auto* mark = JobButton("travel.places.mark", "Mark Spot", "Adds where you stand to the list", [browser] {
                PostJob([browser] {
                    const auto at = players::Feet(game::Pawn());
                    if (!at)
                        return Alert(L"You aren't anywhere right now");
                    static int number = 0;
                    spots.push_back({engine::MakeWeak(Area()), *at, ++number});
                    Refill(browser);
                    Tell(std::format(L"Marked spot {}", number));
                });
            });
            Lock(*mark);
            browser->extras = {mark};
            browser->wait = NeedsGame();
            browser->block = []() -> std::string { return game::Joined() ? "Only the host can use this" : ""; };
            catalog::AddBrowser(page, "Teleport", browser);
            browser->runSecond->block = Also(browser->runSecond->block, [browser]() -> std::string {
                const auto entry = browser->SelectedEntry();
                return entry && entry->category != SpotCategory ? "Not one of your spots" : "";
            });
            // Nearest first, until the player picks another order.
            browser->sort->Pick(2);
            ticker::WhileMenuOpen([browser, pace = Pace(500)]() mutable {
                if (browser->Listed() && game::HasSave() && pace.Due())
                    Refill(browser);
            });
        }

        Button* Home()
        {
            auto* row = JobButton("travel.quick.ward", "Ward 13", "Home, from anywhere", [] {
                PostJob([] {
                    const auto& zones = world::Zones();
                    const auto ward = std::ranges::find(zones, "Ward 13", &world::Zone::name);
                    if (ward == zones.end())
                        return Alert(L"Ward 13 isn't open yet");
                    if (!world::TravelTo(*ward))
                        return Alert(L"The game won't travel now");
                    Tell(L"Heading home");
                });
            });
            Lock(*row);
            return row;
        }

        Button* LastStone()
        {
            auto* row = JobButton("travel.quick.stone", "Last World Stone", "Back to where you last rested", [] {
                PostJob([] {
                    if (!game::Call(game::GameMode(), "TravelToLastCheckpoint",
                            [](game::Params& params) { return params.Set<ue::UObject*>("Source", game::Pawn()); }))
                        Alert(L"Not in this game version. Check for an update");
                });
            });
            Lock(*row);
            return row;
        }
    }

    void AddTravel()
    {
        auto& page = catalog::AddPage("Travel", "map-pin");
        AddNearby(page);
        auto& tab = catalog::AddTab(page, "Quick");
        catalog::Add(tab, "Quick Travel", {Home(), LastStone()}).Look("map-pin", "cyan");
    }
}
