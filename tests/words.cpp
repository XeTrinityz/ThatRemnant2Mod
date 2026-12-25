#include "game/words.h"

#include <cstdio>

int main()
{
    struct Case
    {
        const char* name;
        const char* want;
    };
    const Case cases[] = {
        {"BoneHarvesterLair_C", "Bone Harvester Lair"},
        {"Bone_HarvesterLair", "Bone Harvester Lair"},
        {"NPCGuard", "NPC Guard"},
        {"GuardNPC", "Guard NPC"},
        {"Door2Lock", "Door2Lock"},
        {"__Door__Lock__", "Door Lock"},
        {"already words", "already words"},
        {"_C", ""},
        {"", ""},
    };

    int failed = 0;
    for (const auto& [name, want] : cases)
    {
        const auto got = trm::game::Words(name);
        if (got == want)
            continue;
        std::printf("\"%s\" gave \"%s\", not \"%s\"\n", name, got.c_str(), want);
        ++failed;
    }
    return failed ? 1 : 0;
}
