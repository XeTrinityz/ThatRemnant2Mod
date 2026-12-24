#pragma once

#include <atomic>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <windows.h>

#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"
#include "xt/unreal/reflect.h"
#include "features/track.h"
#include "game/game.h"
#include "game/stats.h"
#include "game/tuning.h"
#include "trm.h"
#include "xt/toast.h"
#include "xt/features/browser.h"
#include "xt/features/catalog.h"
#include "xt/features/feature.h"
#include "xt/features/ticker.h"

// Shared by the game pages.
namespace trm::pages
{
    // Why a row is locked when the ProcessEvent hook didn't go in. The log says what failed.
    inline constexpr const char* NoHook = "Couldn't hook the game. Check the log";

    // Set when the game turns out not to have what a row needs, so the row locks instead of doing nothing.
    using Missing = std::shared_ptr<std::atomic<bool>>;

    inline Missing NewMissing()
    {
        return std::make_shared<std::atomic<bool>>(false);
    }

    // What a job on the game thread has to say goes out as a toast under the row it ran for.
    namespace report
    {
        // Game thread. The row whose job is running, and whether the job has said anything yet.
        inline Feature* row = nullptr;
        inline bool said = false;
        // The button being pressed, on the thread that pressed it.
        inline thread_local Feature* pressed = nullptr;

        inline void Say(const std::wstring& message, bool failed)
        {
            const int wide = static_cast<int>(message.size());
            std::string text(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, message.data(), wide, nullptr, 0, nullptr, nullptr)), '\0');
            WideCharToMultiByte(CP_UTF8, 0, message.data(), wide, text.data(), static_cast<int>(text.size()), nullptr, nullptr);
            if (row)
            {
                said = true;
                row->Flash(std::move(text), failed);
            }
            else if (failed)
                toast::Warn(std::move(text));
            else
                toast::Success(std::move(text));
        }
    }

    // Game thread. Says why a job couldn't act, like "No weapon in hand", as a warning.
    inline void Alert(const std::wstring& message)
    {
        report::Say(message, true);
    }

    // Game thread. Says what a job did, in place of the plain Done.
    inline void Tell(const std::wstring& message)
    {
        report::Say(message, false);
    }

    // Game thread. Runs a row's job, then says Done under the row's name unless the job said something itself.
    template <class Job>
    void RunFor(Feature* row, Job&& job)
    {
        report::row = row;
        report::said = false;
        job();
        if (!report::said)
            row->Flash({});
        report::row = nullptr;
    }

    // Runs a job on the game thread for a row, which then says how it went.
    template <class Job>
    void PostFor(Feature* row, Job job)
    {
        gamethread::Post([row, job = std::move(job)]() mutable { RunFor(row, job); });
    }

    // Runs a job on the game thread, for the row being pressed when there is one.
    template <class Job>
    void PostJob(Job job)
    {
        if (auto* row = report::pressed)
            PostFor(row, std::move(job));
        else
            gamethread::Post([job = std::move(job)]() mutable {
                // A row's job that faulted leaves its row set, and this one isn't that row's.
                report::row = nullptr;
                job();
            });
    }

    // Wraps what a button runs, so the jobs it posts know their row. `self` holds the row once it's made.
    inline std::function<void()> Pressing(std::shared_ptr<Feature*> self, std::function<void()> press)
    {
        return [self, press = std::move(press)] {
            struct Scope
            {
                ~Scope() { report::pressed = nullptr; }
            } scope;
            report::pressed = *self;
            press();
        };
    }

    // A button whose jobs say how they went.
    inline Button* JobButton(std::string id, std::string label, std::string help, std::function<void()> press)
    {
        auto self = std::make_shared<Feature*>(nullptr);
        auto* row = catalog::Make<Button>(std::move(id), std::move(label), std::move(help), Pressing(self, std::move(press)));
        *self = row;
        return row;
    }

    // Why a game row can't be used right now.
    inline std::function<std::string()> NeedsGame(Missing missing = nullptr, bool (*ready)() = &game::HasSave)
    {
        return [missing, ready]() -> std::string {
            if (missing && *missing)
                return "Not in this game version. Check for an update";
            if (!gamethread::Running())
                return NoHook;
            if (!game::HasSave())
                return "Load a save first";
            if (!ready())
                return "Not ready yet";
            return {};
        };
    }

    // Locks a row the way most game rows are. It only locks the row, so what's on keeps its hold through a loading screen
    // and in the main menu, like day length. A tick that finds a piece of the game
    // missing keeps trying, since some pieces only turn up later.
    inline void Lock(Feature& row, Missing missing = nullptr, bool (*ready)() = &game::HasSave)
    {
        row.wait = NeedsGame(missing, ready);
        row.block = []() -> std::string { return game::Joined() ? "Only the host can use this" : ""; };
    }

    // For rows that only show something, which work in anyone's game.
    inline void LockView(Feature& row)
    {
        row.wait = NeedsGame();
    }

    // Holds one of the character's own stats at the slider's value above what the game gives.
    inline Slider* StatSlider(const char* id, const char* label, const char* help, const char* stat, float least, float most, float step,
        const char* unit = "%")
    {
        auto* row = catalog::Make<Slider>(id, label, help, least, most, step, 0.0f, unit);
        Lock(*row);
        row->text = [unit = std::string(unit)](float value) { return std::format("{}{:g}{}", value > 0 ? "+" : "", value, unit); };
        row->tick = [row, stat] { stats::Hold(row, stat, row->Value()); };
        row->restore = [row] { stats::Release(row); };
        return row;
    }

    // Metres as the rows show them. Nothing below 0, which means there's nothing there.
    inline std::string Distance(float metres)
    {
        if (metres < 0)
            return {};
        return metres < 1000 ? std::format("{:.0f} m", metres) : std::format("{:.1f} km", metres / 1000);
    }

    // A lock with one more reason after `first`, which wins when both apply.
    inline std::function<std::string()> Also(std::function<std::string()> first, std::function<std::string()> then)
    {
        return [first = std::move(first), then = std::move(then)]() -> std::string {
            if (auto why = first ? first() : std::string{}; !why.empty())
                return why;
            return then();
        };
    }

    // True once every `every` milliseconds, for ticks that don't need each frame. One per row.
    class Pace
    {
    public:
        explicit Pace(ULONGLONG every) : every(every)
        {
        }

        bool Due()
        {
            const ULONGLONG now = GetTickCount64();
            if (now - last < every)
                return false;
            last = now;
            return true;
        }

    private:
        ULONGLONG every;
        ULONGLONG last = 0;
    };

    // Holds a set of the game's numbers while the row is on, and locks the row when a patch took one of them away.
    template <class Row, class Change>
    void Hold(Row* row, std::vector<tuning::Source> sources, Change change)
    {
        const auto held = std::make_shared<tuning::Held>(std::move(sources));
        const auto missing = NewMissing();
        Lock(*row, missing);
        row->tick = [row, held, missing, change] {
            held->Keep([row, &change](double original) { return change(row, original); });
            if (held->Missing())
                *missing = true;
        };
        row->restore = [held] { held->Drop(); };
    }

    // A slider in percent of the game's own numbers.
    inline Slider* ScaleSlider(const char* id, const char* label, const char* help, float least, float most, float step,
        std::vector<tuning::Source> sources)
    {
        auto* row = catalog::Make<Slider>(id, label, help, least, most, step, 100.0f, "%");
        Hold(row, std::move(sources), [](Slider* slider, double original) { return original * slider->Value() / 100.0; });
        return row;
    }
}
