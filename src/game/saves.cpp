#include "game/saves.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <format>
#include <fstream>
#include <utility>
#include <windows.h>

#include "game/game.h"
#include "trm.h"
#include "xt/core/log.h"
#include "xt/core/paths.h"
#include "xt/unreal/engine.h"

namespace trm::saves
{
    namespace
    {
        namespace fs = std::filesystem;

        std::function<void(bool)> waiting;
        ULONGLONG copyAt = 0;

        fs::path GameFolder()
        {
            wchar_t local[MAX_PATH]{};
            if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH))
                return {};
            return fs::path(local) / L"Remnant2" / L"Saved" / L"SaveGames";
        }

        fs::path Ours()
        {
            return paths::DataDir() / L"saves";
        }

        fs::path QueueFile()
        {
            return Ours() / L"restore.txt";
        }

        bool CopyAll(const fs::path& from, const fs::path& to)
        {
            std::error_code error;
            fs::create_directories(to, error);
            fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, error);
            if (error)
                log::Warn("copying saves failed: {}", error.message());
            return !error;
        }

        std::string NewName(const char* start)
        {
            SYSTEMTIME now;
            GetLocalTime(&now);
            return std::format("{}{:04}-{:02}-{:02} {:02}.{:02}.{:02}", start, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        }

        bool Keep(const char* start)
        {
            std::error_code error;
            const auto game = GameFolder();
            if (game.empty() || !fs::exists(game, error))
                return false;
            const auto to = Ours() / NewName(start);
            if (CopyAll(game, to))
                return true;
            fs::remove_all(to, error);
            return false;
        }

        // Names come from All, so nothing outside our folder is ever touched.
        fs::path FolderOf(const std::string& name)
        {
            const auto copies = All();
            const auto it = std::ranges::find(copies, name, &Copy::name);
            return it == copies.end() ? fs::path{} : it->folder;
        }
    }

    std::vector<Copy> All()
    {
        std::vector<Copy> copies;
        std::error_code error;
        for (const auto& entry : fs::directory_iterator(Ours(), error))
            if (entry.is_directory(error))
                copies.push_back({paths::Text(entry.path().filename()), entry.path(), entry.last_write_time(error)});
        return copies;
    }

    void Make(std::function<void(bool)> done)
    {
        // The game writes the file a moment later, on a thread of its own.
        constexpr ULONGLONG Written = 3000;
        const bool playing = game::HasSave();
        if (playing)
        {
            const std::wstring reason = L"Backup";
            const auto size = static_cast<int32_t>(reason.size() + 1);
            const ue::FString text{reason.c_str(), size, size};
            game::Call(game::Defaults("PersistenceBlueprintFunctionLibrary"), "CommitSave", [&](game::Params& params) {
                return params.Set<ue::UObject*>("WorldContextObject", engine::World()) && params.Set("Reason", text);
            });
        }
        waiting = std::move(done);
        copyAt = GetTickCount64() + (playing ? Written : 0);
    }

    void Update()
    {
        if (!waiting || GetTickCount64() < copyAt)
            return;
        const auto done = std::exchange(waiting, {});
        done(Keep(""));
    }

    bool Delete(const std::string& name)
    {
        const auto folder = FolderOf(name);
        if (folder.empty())
            return false;
        std::error_code error;
        fs::remove_all(folder, error);
        if (Queued() == name)
            fs::remove(QueueFile(), error);
        return !fs::exists(folder, error);
    }

    bool Queue(const std::string& name)
    {
        if (FolderOf(name).empty())
            return false;
        std::ofstream file(QueueFile(), std::ios::trunc);
        file << name;
        return file.good();
    }

    std::string Queued()
    {
        std::ifstream file(QueueFile());
        std::string name;
        std::getline(file, name);
        return name;
    }

    void PutBack()
    {
        const auto name = Queued();
        if (name.empty())
            return;
        std::error_code error;
        fs::remove(QueueFile(), error);
        const auto folder = FolderOf(name);
        if (folder.empty() || !Keep("Before restoring "))
            return log::Warn("couldn't restore the saves from {}", name);
        if (CopyAll(folder, GameFolder()))
            log::Info("restored the saves from {}", name);
    }
}
