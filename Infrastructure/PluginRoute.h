#pragma once

#include <cstdint>
#include <string_view>

namespace PluginRoute
{
    enum Choice { Default, BuiltIn, Plugin };

    constexpr Choice Resolve(int saved, bool builtIn, bool hasPath) noexcept
    {
        // Before explicit choices, a matching path always took precedence.
        if (saved == -1) return hasPath ? Plugin : builtIn ? BuiltIn : Default;
        return saved == Plugin ? Plugin : saved == BuiltIn ? BuiltIn : Default;
    }

    constexpr uint32_t Missing = UINT32_MAX;

    template<typename DescriptorAt>
    uint32_t FindModel(std::string_view id, uint32_t count, DescriptorAt descriptorAt)
    {
        if (id.empty()) return count ? 0 : Missing;
        for (uint32_t i = 0; i < count; ++i)
        {
            const auto * descriptor = descriptorAt(i);
            if (descriptor && descriptor->id && id == descriptor->id) return i;
        }
        return Missing;
    }
}
