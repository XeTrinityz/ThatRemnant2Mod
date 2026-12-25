#include "pages/pages.h"

#include <algorithm>
#include <cmath>

#include "game/players.h"
#include "pages/common.h"

namespace trm::pages
{
    namespace
    {
        enum State
        {
            You,
            Fine,
            Down,
            Dead,
            Travelling,
        };

        std::vector<players::Player> Others()
        {
            auto all = players::All();
            std::erase_if(all, [](const players::Player& player) { return player.me; });
            return all;
        }

        std::string NeedsFriends()
        {
            return players::Friends() ? "" : "Nobody has joined you";
        }

        void Refill(Browser* browser)
        {
            const auto here = game::Where(game::Pawn());
            std::vector<xt::browse::Entry> entries;
            for (const auto& player : players::All())
            {
                xt::browse::Entry entry;
                entry.key = player.key;
                entry.name = player.name.empty() ? "Player" : player.name;
                entry.state = player.me                                       ? You
                              : player.state == players::State::Down       ? Down
                              : player.state == players::State::Dead       ? Dead
                              : player.state == players::State::Travelling ? Travelling
                                                                           : Fine;
                entry.values = {-1, -1};
                if (player.pawn)
                {
                    const auto worn = players::Archetypes(player.pawn);
                    for (const auto& name : worn)
                        entry.detail += (entry.detail.empty() ? "" : ", ") + name;
                    entry.values[0] = std::round(game::Return<float>(player.pawn, "GetHealthPercentage").value_or(0) * 100);
                    const auto at = game::Where(player.pawn);
                    if (here && at && !player.me)
                        entry.values[1] = static_cast<float>(std::hypot(at->X - here->X, at->Y - here->Y, at->Z - here->Z) / 100);
                }
                entry.about = player.host ? "Role: Host" : "Role: Guest";
                if (!player.me && player.ping > 0)
                    entry.about += std::format("\nPing: {:.0f} ms", player.ping);
                entries.push_back(std::move(entry));
            }
            browser->Set(std::move(entries));
        }

        // Runs something for the player picked in the list, who may have left since it was drawn.
        template <class Job>
        xt::browse::Outcome For(uint64_t key, Job job)
        {
            const auto all = players::All();
            const auto player = std::ranges::find(all, key, &players::Player::key);
            return player == all.end() ? xt::browse::Outcome{"They left", true} : job(*player);
        }

        xt::browse::Outcome GoTo(const players::Player& player)
        {
            const auto to = players::Feet(player.pawn);
            if (!to)
                return {"They aren't anywhere right now", true};
            return players::Move(game::Pawn(), *to, true) ? xt::browse::Outcome{} : xt::browse::Outcome{"No room to land there", true};
        }

        xt::browse::Outcome BringHere(const players::Player& player)
        {
            const auto to = players::Feet(game::Pawn());
            if (!player.pawn || !to)
                return {"They aren't anywhere right now", true};
            return players::Move(player.pawn, *to, true) ? xt::browse::Outcome{} : xt::browse::Outcome{"No room beside you", true};
        }

        xt::browse::Outcome PickUp(const players::Player& player)
        {
            if (player.state == players::State::Dead)
                return players::BringBack(player) ? xt::browse::Outcome{"On their way back"} : xt::browse::Outcome{"The game won't bring them back now", true};
            if (player.state != players::State::Down)
                return {"They're on their feet", true};
            players::StandUp(player.pawn);
            return {};
        }

        const std::vector<const char*> Everything{"Health", "Ammo", "DragonHearts", "Cooldowns", "ModPower"};

        xt::browse::Outcome FillUp(const players::Player& player)
        {
            if (!player.pawn)
                return {"They aren't anywhere right now", true};
            players::StandUp(player.pawn);
            return players::Replenish(player.pawn, Everything) ? xt::browse::Outcome{} : xt::browse::Outcome{"Not in this game version. Check for an update", true};
        }

        // A button for the player picked in the list.
        Button* PickedButton(Browser* browser, const char* id, const char* label, const char* help, xt::browse::Outcome (*run)(const players::Player&))
        {
            auto* row = JobButton(id, label, help, [browser, run] {
                PostJob([browser, key = browser->SelectedKey(), run] {
                    const auto said = For(key, run);
                    Refill(browser);
                    if (!said.text.empty())
                        report::Say(std::wstring(said.text.begin(), said.text.end()), said.failed);
                });
            });
            Lock(*row);
            row->block = Also(row->block, [browser]() -> std::string { return browser->Locked(); });
            return row;
        }

        void AddList(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("players.session.list", "Players", "Everyone in your session");
            browser->categories = {{"Players", "user", "emerald"}};
            browser->states = {"You", "Fine", "Down", "Dead", "Travelling"};
            browser->columns = {{"Health", "", [](float percent) { return percent < 0 ? std::string{} : std::format("{:.0f}%", percent); }}, {"Distance", "", [](float metres) { return Distance(metres); }}};
            browser->primary.label = "Go To";
            browser->primary.help = "You land beside them";
            browser->primary.run = [browser](const xt::browse::Entry& entry, int) {
                const auto said = For(entry.key, &GoTo);
                Refill(browser);
                return said;
            };
            browser->secondary.label = "Bring Here";
            browser->secondary.help = "They land beside you";
            browser->secondary.run = [browser](const xt::browse::Entry& entry, int) {
                const auto said = For(entry.key, &BringHere);
                Refill(browser);
                return said;
            };
            auto* revive = PickedButton(browser, "players.session.revive", "Revive", "Up again, down or dead", &PickUp);
            auto* refill = PickedButton(browser, "players.session.refill", "Refill Everything", "Health, relic, ammo, skills and mods", &FillUp);
            browser->more = [revive, refill](const xt::browse::Entry&) { return std::vector<Feature*>{revive, refill}; };
            // Someone who joined can still look at the list.
            browser->lock = [](const xt::browse::Entry& entry) -> std::string {
                return game::Joined() ? "Only the host can use this" : entry.state == You ? "That's you" : "";
            };
            browser->wait = NeedsGame();
            catalog::AddBrowser(page, "Players", browser);
            ticker::WhileMenuOpen([browser, pace = Pace(500)]() mutable {
                if (browser->Listed() && game::HasSave() && pace.Due())
                    Refill(browser);
            });
        }

        // Runs for every friend with a body. `run` says whether it worked for them.
        Button* EveryoneButton(const char* id, const char* label, const char* help, bool (*run)(const players::Player&), const wchar_t* nobody)
        {
            auto* row = JobButton(id, label, help, [run, nobody] {
                PostJob([run, nobody] {
                    int count = 0;
                    for (const auto& player : Others())
                        count += run(player);
                    if (!count)
                        return Alert(nobody);
                    Tell(std::format(L"{} player{}", count, count == 1 ? L"" : L"s"));
                });
            });
            Lock(*row);
            row->wait = Also(row->wait, &NeedsFriends);
            return row;
        }

        void AddFriends(catalog::Page& page)
        {
            auto* protect = catalog::Make<Toggle>("players.friends.protect", "Protect Friends", "Nothing hurts them");
            Lock(*protect);
            protect->tick = [pace = Pace(250)]() mutable {
                if (pace.Due() && players::Friends())
                    for (const auto& player : Others())
                        if (player.pawn)
                        {
                            players::StandUp(player.pawn);
                            players::Protect(player.pawn, true);
                        }
            };
            protect->restore = [] {
                for (const auto& player : Others())
                    if (player.pawn)
                        players::Protect(player.pawn, false);
            };

            auto* stocked = catalog::Make<Toggle>("players.friends.stocked", "Keep Friends Stocked", "Relic, ammo, skills and mods stay full");
            Lock(*stocked);
            stocked->tick = [pace = Pace(500)]() mutable {
                if (pace.Due() && players::Friends())
                    for (const auto& player : Others())
                        if (player.pawn)
                        {
                            if (players::PoolsShort(player.pawn))
                                players::Replenish(player.pawn, {"Ammo", "DragonHearts"});
                            if (players::CoolingDown(player.pawn))
                                players::Replenish(player.pawn, {"Cooldowns"});
                            if (players::ModsShort(player.pawn) && !players::ModRunning(player.pawn))
                                players::Replenish(player.pawn, {"ModPower"});
                        }
            };

            auto& tab = catalog::AddTab(page, "Friends");
            catalog::Add(tab, "While You Host", {protect, stocked}).Look("shield", "rose");
            catalog::Add(tab, "Everyone",
                {EveryoneButton("players.friends.revive", "Revive Friends", "Up again, down or dead",
                     [](const players::Player& player) { return player.state != players::State::Fine && !PickUp(player).failed; }, L"Nobody to bring back now"),
                    EveryoneButton("players.friends.refill", "Refill Friends", "Health, relic, ammo, skills and mods",
                        [](const players::Player& player) { return !FillUp(player).failed; }, L"Nobody is around"),
                    EveryoneButton("players.friends.bring", "Bring Friends Here", "They land beside you",
                        [](const players::Player& player) { return !BringHere(player).failed; }, L"No room beside you")})
                .Look("users", "emerald");
        }
    }

    void AddPlayers()
    {
        auto& page = catalog::AddPage("Players", "users");
        AddList(page);
        AddFriends(page);
    }
}
