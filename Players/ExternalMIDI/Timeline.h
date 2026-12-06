#pragma once

#include "../PortSysEx.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace ExternalMIDI
{
    constexpr size_t OutputCount = 4;
    using OutputDevices = std::array<std::wstring, OutputCount>;
    constexpr std::array<const char *, OutputCount> OutputLabels = {"Primary", "Secondary", "Tertiary", "Fourth"};
    constexpr size_t MaxSequenceBytes = 64 * 1024 * 1024;
    constexpr double GSResetSettleSeconds = 0.050;

    struct Event
    {
        double Seconds = 0;
        uint32_t Message = 0;
        std::vector<uint8_t> SysEx;
        uint8_t Port = 0;
        bool SettleAfterSend = false;

        bool IsNote() const noexcept
        {
            const auto Type = Message & 0xF0;
            return SysEx.empty() && (Type == 0x80 || Type == 0x90);
        }
    };

    enum class GSRouting { Local, Shared, Opposite };

    inline GSRouting AdaptRolandGS(Event & Item, bool HasRolandAB)
    {
        auto & Data = Item.SysEx;
        if (Data.size() < 11 || Data[0] != 0xF0 || Data[1] != 0x41 || Data[2] > 0x1F ||
            Data[3] != PortSysEx::GSModel || Data[4] != PortSysEx::GSDataSet || Data.back() != 0xF7 ||
            std::any_of(Data.begin() + 5, Data.end() - 1, [](uint8_t Byte) { return Byte >= 0x80; }) ||
            PortSysEx::GSChecksum(Data.data() + 5, Data.size() - 7) != Data[Data.size() - 2])
            return GSRouting::Local;

        const auto High = Data[5], Middle = Data[6], Low = Data[7];
        if (Data.size() == 11 && Middle == 0 && Low == 0x7F &&
            ((High == 0 && Data[8] <= 1) || (High == 0x40 && Data[8] == 0)))
        {
            // SC-88 System Mode Set initializes GS but also changes the
            // module topology. For separate synths, initialize without it.
            Data[5] = 0x40;
            Data[8] = 0;
            Data[9] = PortSysEx::GSChecksum(Data.data() + 5, 4);
            Item.SettleAfterSend = true;
            return Item.Port == 0 ? GSRouting::Shared : GSRouting::Local;
        }
        if (HasRolandAB && (High == 0x50 || High == 0x51))
        {
            Data[5] -= 0x10;
            Data[Data.size() - 2] = PortSysEx::GSChecksum(Data.data() + 5, Data.size() - 7);
            return GSRouting::Opposite;
        }
        if (Item.Port != 0 || High != 0x40) return GSRouting::Local;
        const size_t End = static_cast<size_t>(Low) + (Data.size() - 10) - 1;
        const bool Common = Middle == 0 && End <= 6;
        const bool Effects = Middle == 1 && ((Low >= 0x30 && End <= 0x3F) || (Low >= 0x50 && End <= 0x5A));
        const bool EQ = Middle == 2 && End <= 3;
        return Common || Effects || EQ ? GSRouting::Shared : GSRouting::Local;
    }

    struct Sequence
    {
        std::string Path;
        unsigned Subsong = 0;
        OutputDevices Devices{};
        double Duration = 0;
        std::vector<Event> Events;

        // The parser supplies logical port indices. Compress only the used
        // indices, so a single-port subsong always uses the primary device.
        void RoutePorts(const std::vector<uint8_t> & ParserPorts = {}, bool SplitGS = false)
        {
            constexpr uint8_t Unused = UINT8_MAX;
            std::array<uint8_t, UINT8_MAX + 1> Mapping;
            Mapping.fill(Unused);
            for (const auto & Item : Events) Mapping[Item.Port] = 0;

            std::array<uint8_t, OutputCount> Used{};
            uint8_t Count = 0;
            for (size_t Index = 0; Index < Mapping.size(); ++Index)
            {
                if (Mapping[Index] == Unused) continue;
                if (Count == OutputCount)
                    throw std::runtime_error("This file uses more than four MIDI ports. No messages were sent.");
                Used[Count++] = static_cast<uint8_t>(Index);
            }
            const auto Raw = [&](uint8_t Index) { return Index < ParserPorts.size() ? ParserPorts[Index] : Index; };
            // Keep the established one- and two-output order. Match the file's
            // port numbers for larger setups even if their tracks are reordered.
            if (Count > 2)
                std::sort(Used.begin(), Used.begin() + Count, [&](uint8_t A, uint8_t B) { return Raw(A) < Raw(B); });
            for (uint8_t Index = 0; Index < Count; ++Index) Mapping[Used[Index]] = Index;
            for (auto & Item : Events) Item.Port = Mapping[Item.Port];

            // The GS adapter describes an A/B split between two separate synths.
            if (!SplitGS || Count != 2) return;
            const uint8_t First = Raw(Used[0]), Second = Raw(Used[1]);
            const bool HasRolandAB = (First == 0 && Second == 1) || (First == 1 && Second == 0);
            std::vector<Event> Routed;
            Routed.reserve(Events.size());
            size_t Bytes = 0;
            const auto Append = [&](Event Item)
            {
                Bytes += sizeof(Item) + Item.SysEx.size();
                if (Bytes > MaxSequenceBytes)
                    throw std::runtime_error("This file exceeds the external MIDI sequence size limit after GS routing.");
                Routed.push_back(std::move(Item));
            };
            for (auto & Item : Events)
            {
                const auto Action = AdaptRolandGS(Item, HasRolandAB);
                if (Action == GSRouting::Shared)
                {
                    auto Other = Item;
                    Other.Port = 1;
                    Append(std::move(Item));
                    Append(std::move(Other));
                }
                else
                {
                    if (Action == GSRouting::Opposite) Item.Port ^= 1;
                    Append(std::move(Item));
                }
            }
            Events = std::move(Routed);
        }

        size_t RequiredOutputs() const noexcept
        {
            size_t Count = 1;
            for (const auto & Item : Events)
                Count = std::max(Count, static_cast<size_t>(Item.Port) + 1);
            return Count;
        }

        void Validate() const
        {
            const auto Count = RequiredOutputs();
            if (Count > Devices.size())
                throw std::runtime_error("Invalid external MIDI output index.");
            for (size_t Index = 0; Index < Count; ++Index)
            {
                if (Devices[Index].empty())
                    throw std::runtime_error(std::string("Select the ") + OutputLabels[Index] +
                        " MIDI output with Configure. No messages were sent.");
                if (std::find(Devices.begin(), Devices.begin() + Index, Devices[Index]) != Devices.begin() + Index)
                    throw std::runtime_error("Required MIDI outputs must be different. No messages were sent.");
            }
            if (!std::isfinite(Duration) || Duration < 0)
                throw std::runtime_error("Invalid external MIDI duration.");
            double Previous = 0;
            for (const auto & Item : Events)
            {
                if (!std::isfinite(Item.Seconds) || Item.Seconds < Previous || Item.Seconds > Duration)
                    throw std::runtime_error("Invalid external MIDI event time.");
                Previous = Item.Seconds;
                if (!Item.SysEx.empty() && (Item.SysEx.front() != 0xF0 || Item.SysEx.back() != 0xF7))
                    throw std::runtime_error("Incomplete MIDI SysEx message.");
            }
        }
    };

    // This class has no device access. Decoding, prefetch and conversion cannot
    // send MIDI; only the transport worker consumes these explicitly timed events.
    class Timeline
    {
    public:
        explicit Timeline(const Sequence & Song) : _Song(Song) { }

        std::vector<Event> Seek(double Seconds)
        {
            if (!std::isfinite(Seconds) || Seconds < 0)
                throw std::runtime_error("Invalid MIDI seek position.");

            _Next = 0;
            std::vector<Event> State;
            struct PortState
            {
                std::array<std::array<uint8_t, 128>, 16> Held{};
                std::array<std::array<uint8_t, 128>, 16> Sustained{};
                std::array<bool, 16> Sustain{};
            };
            std::array<PortState, OutputCount> Ports{};
            while (_Next < _Song.Events.size() && _Song.Events[_Next].Seconds < Seconds)
            {
                const auto & Item = _Song.Events[_Next++];
                auto & Port = Ports[Item.Port];
                auto & Held = Port.Held;
                auto & Sustained = Port.Sustained;
                auto & Sustain = Port.Sustain;
                const auto Type = Item.Message & 0xF0;
                const auto Channel = Item.Message & 0x0F;
                const auto Key = (Item.Message >> 8) & 0x7F;
                const auto Value = (Item.Message >> 16) & 0x7F;

                // State messages remain in file order, including bank/program,
                // RPN/NRPN and mid-song custom-voice dumps. Never replay old attacks.
                if (!Item.IsNote())
                {
                    State.push_back(Item);
                    if (!Item.SysEx.empty())
                    {
                        if (IsReset(Item.SysEx))
                        {
                            Port = {};
                        }
                    }
                    else if (Type == 0xB0)
                    {
                        if (Key == 64)
                        {
                            Sustain[Channel] = Value >= 64;
                            if (!Sustain[Channel]) Sustained[Channel] = {};
                        }
                        if (Key == 120 || Key == 123)
                        {
                            Held[Channel] = {};
                            Sustained[Channel] = {};
                        }
                        if (Key == 121)
                        {
                            Sustain[Channel] = false;
                            Sustained[Channel] = {};
                        }
                    }
                    continue;
                }
                if (Type == 0x90 && Value != 0)
                {
                    Held[Channel][Key] = static_cast<uint8_t>(Value);
                    Sustained[Channel][Key] = 0;
                }
                else
                {
                    if (Sustain[Channel]) Sustained[Channel][Key] = Held[Channel][Key];
                    Held[Channel][Key] = 0;
                }
            }

            for (uint8_t Port = 0; Port < OutputCount; ++Port)
                for (unsigned Channel = 0; Channel < 16; ++Channel)
                    for (unsigned Key = 0; Key < 128; ++Key)
                    {
                        if (const auto Velocity = Ports[Port].Held[Channel][Key])
                            State.push_back({ Seconds, 0x90u | Channel | (Key << 8) | (Velocity << 16), {}, Port });
                        else if (const auto Velocity = Ports[Port].Sustained[Channel][Key])
                        {
                            State.push_back({ Seconds, 0x90u | Channel | (Key << 8) | (Velocity << 16), {}, Port });
                            State.push_back({ Seconds, 0x80u | Channel | (Key << 8), {}, Port });
                        }
                    }
            return State;
        }

        template<typename Send>
        void DispatchThrough(double Seconds, Send && Output)
        {
            while (_Next < _Song.Events.size() && _Song.Events[_Next].Seconds <= Seconds)
            {
                if (!Output(_Song.Events[_Next])) return;
                ++_Next;
            }
        }

    private:
        static bool IsReset(const std::vector<uint8_t> & Data) noexcept
        {
            if (Data.size() == 6 && Data[1] == 0x7E && Data[3] == 9 && (Data[4] == 1 || Data[4] == 3)) return true;
            if (Data.size() == 9 && Data[1] == 0x43 && Data[3] == 0x4C &&
                Data[4] == 0 && Data[5] == 0 && Data[6] == 0x7E && Data[7] == 0) return true;
            return Data.size() == 11 && Data[1] == 0x41 && Data[3] == 0x42 &&
                Data[4] == 0x12 && Data[5] == 0x40 && Data[6] == 0 && Data[7] == 0x7F && Data[8] == 0 && Data[9] == 0x41;
        }

        const Sequence & _Song;
        size_t _Next = 0;
    };

    class Clock
    {
    public:
        static constexpr double LeaseSeconds = 0.100;

        void Update(double Position, double Now) noexcept
        {
            _Position = Position;
            _Updated = Now;
        }

        bool IsFresh(double Now) const noexcept
        {
            return std::isfinite(_Position) && _Position >= 0 &&
                Now >= _Updated && Now - _Updated <= LeaseSeconds;
        }

        double Position(double Now) const noexcept { return _Position + std::max(0.0, Now - _Updated); }

    private:
        double _Position = -1;
        double _Updated = 0;
    };
}
