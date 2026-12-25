#pragma once

#include <string>
#include <string_view>

namespace trm::game
{
    // A class or object name as words, like "Bone Harvester Lair" for BoneHarvesterLair_C.
    std::string Words(std::string_view name);
}
