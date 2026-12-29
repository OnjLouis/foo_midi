#pragma once

#include <cstdint>

enum class MIDIFlavor
{
    Default = 0, GM, GM2, SC55, SC88, SC88Pro, SC8820, XG, None, GS_MT32
};

namespace SoftwareFlavor
{
    constexpr bool OverrideReset(MIDIFlavor flavor) noexcept
    {
        return flavor != MIDIFlavor::None && flavor != MIDIFlavor::Default;
    }

    constexpr uint8_t InitialBank(MIDIFlavor flavor, uint8_t channel) noexcept
    {
        if (flavor == MIDIFlavor::GS_MT32 && channel != 9)
            return channel < 9 ? 127 : 126;
        return 0;
    }

    constexpr uint32_t MapEvent(MIDIFlavor flavor, uint32_t data) noexcept
    {
        if (flavor != MIDIFlavor::GS_MT32) return data;
        // Keep explicit variations, but remap the default map and standard kit.
        if ((data & 0xffffu) == 0xc9) return data | 0x7f00u;
        if ((data & 0x7ffff0u) == 0x20b0) return data | 0x10000u;
        if ((data & 0xfff0u) != 0xb0 || (data & 15) == 9)
            return data;
        const auto bank = (data >> 16) & 127;
        if (bank != 0 && bank != 127) return data;
        return (data & 0xff00ffffu) | (uint32_t(InitialBank(flavor, data & 15)) << 16);
    }
}
