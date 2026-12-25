#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Copies of the game's save folder, kept beside the mod's settings. Any thread.
namespace trm::saves
{
    struct Copy
    {
        std::string name;
        std::filesystem::path folder;
        std::filesystem::file_time_type made;
    };

    std::vector<Copy> All();
    // Game thread. Has the game save first when a character is loaded, then copies. `done` hears whether it worked.
    void Make(std::function<void(bool)> done);
    // Game thread, every tick.
    void Update();
    bool Delete(const std::string& name);

    // The game keeps its saves in memory and writes over them, so a copy only goes back before the game reads them.
    bool Queue(const std::string& name);
    std::string Queued();
    // Before the game reads its saves. Keeps a copy of what it replaces.
    void PutBack();
}
