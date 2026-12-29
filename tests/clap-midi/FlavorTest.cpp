#include <initializer_list>
#include "../../Infrastructure/SoftwareFlavor.h"

int main()
{
    using namespace SoftwareFlavor;
    if (OverrideReset(MIDIFlavor::None) || OverrideReset(MIDIFlavor::Default) ||
        !OverrideReset(MIDIFlavor::XG) || static_cast<int>(MIDIFlavor::None) != 8) return 1;
    for (unsigned ch = 0; ch < 16; ++ch)
    {
        const unsigned message = 0x030000b0u + ch;
        const unsigned bank = ch == 9 ? 0 : ch < 9 ? 127 : 126;
        if (MapEvent(MIDIFlavor::GS_MT32, message) != (message | (bank << 16))) return 2;
        if (MapEvent(MIDIFlavor::None, message) != message) return 3;
        for (auto other : {message | 0x2000u, message | 0x20000u, message + 16})
            if (MapEvent(MIDIFlavor::GS_MT32, other) != other) return 4;
        if (ch >= 10 && MapEvent(MIDIFlavor::GS_MT32, message | 0x7f0000u) != (message | 0x7e0000u)) return 5;
    }
}
