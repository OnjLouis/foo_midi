#pragma once

#include "../Players/ExternalMIDI/Timeline.h"
#include <memory>

namespace ExternalMIDI
{
    void Register(std::shared_ptr<const Sequence> Song);
    OutputDevices LoadOutputDevices();
    void SaveOutputDevices(const OutputDevices & Devices);
    bool Configure(HWND Parent, OutputDevices & Devices, bool & SplitGS);
}
