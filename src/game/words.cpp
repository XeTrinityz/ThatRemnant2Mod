#include "game/words.h"

namespace trm::game
{
    std::string Words(std::string_view name)
    {
        if (name.ends_with("_C"))
            name.remove_suffix(2);
        const auto upper = [](char c) { return c >= 'A' && c <= 'Z'; };
        const auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
        std::string out;
        for (size_t i = 0; i < name.size(); ++i)
        {
            const char c = name[i];
            if (c == '_')
            {
                if (!out.empty() && out.back() != ' ')
                    out += ' ';
                continue;
            }
            const bool starts = i > 0 && upper(c) && (lower(name[i - 1]) || (upper(name[i - 1]) && i + 1 < name.size() && lower(name[i + 1])));
            if (starts && !out.empty() && out.back() != ' ')
                out += ' ';
            out += c;
        }
        while (out.ends_with(' '))
            out.pop_back();
        return out;
    }
}
