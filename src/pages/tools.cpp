#include "pages/pages.h"

#include <vector>

#include "game/saves.h"
#include "pages/common.h"

namespace trm::pages
{
    namespace
    {
        uint64_t KeyOf(const std::string& name)
        {
            return std::hash<std::string>{}(name) | 1;
        }

        void Refill(Browser* browser)
        {
            std::vector<xt::browse::Entry> entries;
            const auto queued = saves::Queued();
            const auto now = std::filesystem::file_time_type::clock::now();
            for (const auto& copy : saves::All())
            {
                xt::browse::Entry entry;
                entry.key = KeyOf(copy.name);
                entry.name = copy.name;
                entry.detail = copy.name == queued ? "Goes back when the game next starts" : "";
                entry.category = copy.name.starts_with("Before") ? 1 : 0;
                entry.values[0] = std::chrono::duration<float, std::ratio<3600>>(now - copy.made).count();
                entries.push_back(std::move(entry));
            }
            browser->Set(std::move(entries));
        }

        void AddSaves(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("tools.saves.list", "Save Backups", "Copies of all your characters");
            browser->categories = {{"Mine", "save", "emerald"}, {"Before a Restore", "clock", "blue"}};
            browser->columns = {{"Age", "", [](float hours) {
                return hours < 0.02f ? std::string("Just now") : hours < 1 ? std::format("{:.0f} min", hours * 60)
                     : hours < 48 ? std::format("{:.0f} h", hours) : std::format("{:.0f} days", hours / 24);
            }}};
            browser->primary.label = "Restore";
            browser->primary.help = "Goes back when the game next starts";
            browser->primary.confirm = "Every character goes back to this copy when you next start the game. What you have then is backed up first.";
            browser->primary.run = [browser](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
                const bool queued = saves::Queue(entry.name);
                Refill(browser);
                return queued ? xt::browse::Outcome{"Restart the game to finish"} : xt::browse::Outcome{"That backup is gone", true};
            };
            browser->secondary.label = "Delete";
            browser->secondary.help = "Only this copy";
            browser->secondary.many = true;
            browser->secondary.confirm = "The backup is gone for good.";
            browser->secondary.run = [browser](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
                const bool gone = saves::Delete(entry.name);
                Refill(browser);
                return gone ? xt::browse::Outcome{"Deleted"} : xt::browse::Outcome{"Couldn't delete it", true};
            };
            const auto self = std::make_shared<Button*>(nullptr);
            *self = catalog::Make<Button>("tools.saves.now", "Back Up Now", "Saves, then copies every character", [browser, self] {
                (*self)->Work();
                gamethread::Post([browser, self] {
                    saves::Make([browser, self](bool made) {
                        Refill(browser);
                        (*self)->Flash(made ? "Backed up" : "Couldn't copy the saves. Check the log", !made);
                    });
                });
            });
            browser->extras = {*self};
            catalog::AddBrowser(page, "Save Backups", browser);
            browser->runSecond->danger = true;
            ticker::WhileMenuOpen([browser, pace = Pace(1000)]() mutable {
                if (browser->Listed() && pace.Due())
                    Refill(browser);
            });
        }

        Toggle* HideHud()
        {
            auto* row = catalog::Make<Toggle>("tools.view.hud", "Hide HUD", "Nothing on screen but the game");
            LockView(*row);
            const auto show = [](bool on) {
                const auto hud = game::Read<ue::UObject*>(game::Controller(), "PlayerController", "MyHUD").value_or(nullptr);
                if (hud)
                    game::Call(hud, "SetHUDVisibility", [on](game::Params& params) { return params.Set("Visible", on); });
            };
            row->tick = [show, pace = Pace(500)]() mutable {
                if (pace.Due())
                    show(false);
            };
            row->restore = [show] { show(true); };
            return row;
        }
    }

    void AddTools()
    {
        auto& page = catalog::AddPage("Tools", "wrench");
        AddSaves(page);
        auto& tab = catalog::AddTab(page, "View");
        catalog::Add(tab, "Screen", {HideHud()}).Look("monitor", "cyan");
    }
}
