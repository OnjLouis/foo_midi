#include "../../Players/ExternalMIDI/Timeline.h"
#include <iostream>
#include <limits>

using namespace ExternalMIDI;

static void Check(bool Value, const char * Name)
{
    if (!Value) throw std::runtime_error(Name);
}

int main()
{
    try
    {
        Sequence Song { "test.mid", 0, {L"Test output"}, 3, {
            {0, 0x000041B0, {}},
            {0, 0x000001B0, {}},
            {0, 0x000005C0, {}},
            {0, 0x00643C90, {}},
            {1, 0, {0xF0, 0x43, 0x10, 0x4C, 0x08, 0, 1, 65, 0xF7}},
            {2, 0x00003C80, {}}
        }};
        Song.Validate();
        Timeline Player(Song);
        std::vector<Event> Sent;
        auto Send = [&](const Event & Item) { Sent.push_back(Item); return true; };
        Check(Sent.empty(), "construction sends nothing");
        Player.DispatchThrough(0, Send);
        Check(Sent.size() == 4, "events at zero retain order");
        Player.DispatchThrough(0.5, Send);
        Check(Sent.size() == 4, "future events not emitted");
        Player.DispatchThrough(1, Send);
        Check(Sent.size() == 5 && !Sent.back().SysEx.empty(), "mid-song SysEx");
        auto State = Player.Seek(1.5);
        Check(State.size() == 5 && State.back().Message == 0x00643C90, "seek restores held note after ordered state");
        Check(State[3].SysEx == Song.Events[4].SysEx, "seek retains custom dump");
        Sent.clear();
        Player.DispatchThrough(1.99, Send);
        Check(Sent.empty(), "seek does not repeat prior events");
        Player.DispatchThrough(2, Send);
        Check(Sent.size() == 1 && Sent[0].Message == 0x00003C80, "seek retains future note-off");
        State = Player.Seek(2.5);
        Check(State.size() == 4, "finished notes not resurrected");
        State = Player.Seek(0);
        Check(State.empty(), "backward seek clears cursor");
        Sent.clear();
        Player.DispatchThrough(0, [](const Event &) { return false; });
        Player.DispatchThrough(0, Send);
        Check(Sent.size() == 4, "cancel leaves cursor at unsent event");

        Sequence SustainSong { "pedal.mid", 0, {L"Test output"}, 3, {
            {0, 0x007F40B0, {}}, {0, 0x00643C90, {}}, {1, 0x00003C80, {}}, {2, 0x000040B0, {}}
        }};
        Timeline Pedal(SustainSong);
        State = Pedal.Seek(1.5);
        Check(State.size() == 3 && (State[1].Message & 0xF0) == 0x90 && (State[2].Message & 0xF0) == 0x80, "sustained note restored without permanent hold");
        Check(Pedal.Seek(2.5).size() == 2, "released pedal drops sustained notes");
        SustainSong.Events.insert(SustainSong.Events.begin() + 3, {1.2, 0, {0xF0, 0x7E, 0x7F, 9, 1, 0xF7}});
        Timeline Reset(SustainSong);
        Check(Reset.Seek(1.5).size() == 2, "reset clears chased active notes");

        Sequence Dual { "dual.mid", 0, {L"Primary", L"Secondary"}, 3, {
            {0, 0x000005C0, {}, 8},
            {0, 0x00643C90, {}, 8},
            {0, 0x00000AC0, {}, 3},
            {0, 0x007F40B0, {}, 3},
            {0, 0x00503C90, {}, 3},
            {1, 0x00003C80, {}, 3},
            {1, 0, {0xF0, 0x7E, 0x7F, 9, 1, 0xF7}, 8}
        } };
        Dual.RoutePorts();
        Dual.Validate();
        Check(Dual.Events[0].Port == 1 && Dual.Events[2].Port == 0, "ports map by logical number, not event order");
        Timeline DualPlayer(Dual);
        State = DualPlayer.Seek(2);
        Check(State.size() == 6 && State[3].Port == 1 && State[3].SysEx == Dual.Events.back().SysEx,
            "seek preserves port and bytes for a reset");
        Check(State[4].Port == 0 && State[4].Message == 0x00503C90 &&
            State[5].Port == 0 && State[5].Message == 0x00003C80,
            "reset on one output does not clear sustained note on the other");
        auto Rejects = [](const Sequence & Candidate)
        {
            try { Candidate.Validate(); } catch (const std::runtime_error &) { return true; }
            return false;
        };
        Dual.Devices[1].clear();
        Check(Rejects(Dual), "dual-port song requires a secondary device");
        Dual.Devices[1] = Dual.Devices[0];
        Check(Rejects(Dual), "dual-port song must not merge channels into one device");
        auto Four = Song;
        Four.Devices = {L"Port A", L"Port B", L"Port C", L"Port D"};
        Four.Events = {
            {0, 0x00644390, {}, 19},
            {0, 0x00644090, {}, 2},
            {0, 0x00644290, {}, 11},
            {0, 0x00644190, {}, 6}
        };
        Four.RoutePorts();
        Four.Validate();
        Check(Four.RequiredOutputs() == 4 && Four.Events[0].Port == 3 && Four.Events[1].Port == 0 &&
            Four.Events[2].Port == 2 && Four.Events[3].Port == 1,
            "four sparse ports map independently in ascending logical order");
        Four.Devices[3].clear();
        Check(Rejects(Four), "a four-port song requires the fourth device");
        Four.Devices[3] = Four.Devices[1];
        Check(Rejects(Four), "nonadjacent duplicate devices are rejected");
        Four.Devices[3].clear();
        Four.Events.pop_back();
        Four.RoutePorts();
        Four.Validate();
        Check(Four.RequiredOutputs() == 3, "three-port file needs only its first three devices");
        auto TooManyPorts = Four;
        TooManyPorts.Events.push_back({1, 0x00644090, {}, 7});
        TooManyPorts.Events.push_back({1, 0x00644090, {}, 9});
        bool TooMany = false;
        try { TooManyPorts.RoutePorts(); } catch (const std::runtime_error &) { TooMany = true; }
        Check(TooMany, "a fifth used port is rejected");
        auto Single = Song;
        for (auto & Item : Single.Events) Item.Port = 9;
        Single.RoutePorts();
        Single.Validate();
        Check(Single.RequiredOutputs() == 1 && Single.Events[0].Port == 0,
            "a single nonzero logical port keeps using the primary device");

        const std::vector<uint8_t> Mode {0xF0,0x41,0x10,0x42,0x12,0,0,0x7F,0,1,0xF7};
        const std::vector<uint8_t> ResetGS {0xF0,0x41,0x10,0x42,0x12,0x40,0,0x7F,0,0x41,0xF7};
        const std::vector<uint8_t> Chorus {0xF0,0x41,0x10,0x42,0x12,0x40,1,0x38,3,4,0xF7};
        const std::vector<uint8_t> Alternate {0xF0,0x41,0x10,0x42,0x12,0x50,0x1A,0x15,2,0x7F,0xF7};
        const std::vector<uint8_t> Local {0xF0,0x41,0x10,0x42,0x12,0x40,0x1A,0x15,2,0x0F,0xF7};
        auto Bad = Alternate;
        Bad[9] = 0;
        const std::vector<uint8_t> Unknown {0xF0,0x43,0x10,0x4C,0,0,0x7E,0,0xF7};
        Sequence Roland { "roland.mid", 0, {L"Primary", L"Secondary"}, 4, {
            {0,0,Mode,0}, {0.1,0,Chorus,0}, {0.2,0,Alternate,0},
            {0.3,0,Local,0}, {0.4,0,Bad,0}, {0.5,0,Unknown,0},
            {1,0x00643C90,{},0}, {1,0x00643C90,{},2}
        } };
        auto Raw = Roland;
        Raw.RoutePorts();
        Check(Raw.Events.size() == 8 && Raw.Events[0].SysEx == Mode &&
            Raw.Events[2].SysEx == Alternate && Raw.Events.back().Port == 1, "raw preserves hardware bytes");
        Roland.RoutePorts({0,7,1}, true);
        Roland.Validate();
        Check(Roland.Events.size() == 10, "only shared reset and chorus duplicate");
        Check(Roland.Events[0].SysEx == ResetGS && Roland.Events[0].Port == 0 &&
            Roland.Events[1].SysEx == ResetGS && Roland.Events[1].Port == 1,
            "SC-88 mode set becomes a valid GS reset for both independent outputs");
        Check(Roland.Events[2].SysEx == Chorus && Roland.Events[3].SysEx == Chorus &&
            Roland.Events[3].Seconds == 0.1 && Roland.Events[3].Port == 1, "shared GS effect keeps its timestamp");
        Check(Roland.Events[4].Port == 1 && Roland.Events[4].SysEx == Local,
            "alternate group uses declared raw port and recalculated checksum");
        Check(Roland.Events[5].Port == 0 && Roland.Events[5].SysEx == Local &&
            Roland.Events[6].Port == 0 && Roland.Events[6].SysEx == Bad &&
            Roland.Events[7].Port == 0 && Roland.Events[7].SysEx == Unknown,
            "local writes, invalid checksums and non-GS messages do not leak across ports");
        Sequence SoloGS { "solo.mid", 0, {L"Primary", L"Secondary"}, 1, {{0,0,Mode,1}} };
        SoloGS.RoutePorts({0,1}, true);
        Check(SoloGS.Events.size() == 1 && SoloGS.Events[0].Port == 0 && SoloGS.Events[0].SysEx == Mode,
            "split mode does not rewrite single-port files");

        Sequence Reordered { "four.mid", 0, {L"Port A", L"Port B", L"Port C", L"Port D"}, 3, {
            {0, 0, Mode, 0},
            {0, 0, Unknown, 2},
            {0, 0, Chorus, 3},
            {0, 0, Alternate, 1}
        } };
        Reordered.RoutePorts({3,1,0,2}, true);
        Reordered.Validate();
        Check(Reordered.Events.size() == 4 &&
            Reordered.Events[0].Port == 3 && Reordered.Events[0].SysEx == Mode &&
            Reordered.Events[1].Port == 0 && Reordered.Events[1].SysEx == Unknown &&
            Reordered.Events[2].Port == 2 && Reordered.Events[2].SysEx == Chorus &&
            Reordered.Events[3].Port == 1 && Reordered.Events[3].SysEx == Alternate,
            "four-output routing follows source port numbers and leaves GS and XG SysEx intact");
        const std::vector<uint8_t> GM {0xF0, 0x7E, 0x7F, 9, 1, 0xF7};
        const std::vector<uint8_t> GM2 {0xF0, 0x7E, 0x7F, 9, 3, 0xF7};
        const std::vector<uint8_t> MUMap {0xF0, 0x43, 0x10, 0x49, 0, 0, 0x12, 1, 0xF7};
        const std::vector<uint8_t> FileMap {0xF0, 0x43, 0x10, 0x49, 0, 0, 0x12, 0, 0xF7};
        const Sequence Hardware { "startup.mid", 0, {L"A", L"B", L"C", L"D"}, 2, {
            {0, 0, Unknown, 0}, {0, 0, FileMap, 0}, {0, 0x00643C90, {}, 0},
            {1, 0, Unknown, 2}, {1, 0x00644090, {}, 2}, {1, 0x00644190, {}, 3}
        } };
        auto Initialized = Hardware;
        Initialized.AddStartup(StartupFlavor::XG, MUVoiceMap::Mode::Native);
        Initialized.Validate();
        Check(Initialized.Events.size() == Hardware.Events.size() + 10,
            "each used output receives XG and the MU map, plus map reapplication after file resets");
        for (size_t Port = 0; Port < OutputCount; ++Port)
        {
            const auto & Reset = Initialized.Events[Port];
            const auto & Map = Initialized.Events[OutputCount + Port];
            Check(Reset.SysEx == Unknown && Reset.Port == Port && Reset.Seconds == 0 && Reset.SettleAfterSend,
                "XG reset goes to each output with settle time");
            Check(Map.SysEx == MUMap && Map.Port == Port && Map.Seconds == 0,
                "all startup resets precede the MU map");
        }
        const auto & Events = Initialized.Events;
        Check(Events[8].SysEx == Unknown && Events[9].SysEx == MUMap &&
            Events[9].Port == 0 && Events[10].SysEx == FileMap && Events[11].Message == Hardware.Events[2].Message,
            "file reset retains its bytes and later explicit map and note");
        Check(Events[12].SysEx == Unknown && Events[13].SysEx == MUMap &&
            Events[13].Seconds == 1 + ResetStartupSeconds && Events[13].Port == 2 && Events[14].Message == Hardware.Events[4].Message,
            "a mid-song reset reapplies the MU map only to its output");
        const auto Chased = Timeline(Initialized).Seek(0.5);
        Check(Chased.size() == 12 && Chased[0].SysEx == Unknown && Chased[10].SysEx == FileMap &&
            Chased.back().IsNote(), "seek chases startup and file state before held notes");

        Check(StartupSettings::FlavorFromConfig(-1) == StartupFlavor::File &&
            StartupSettings::FlavorFromConfig(100) == StartupFlavor::File &&
            StartupSettings::FlavorFromConfig(7) == StartupFlavor::XG,
            "invalid stored flavor never sends setup and valid settings round trip");

        const Sequence Solo { "single.mid", 0, {L"A", L"B"}, 1, {{0, 0x00643C90, {}, 0}} };
        auto Setup = Solo;
        Setup.AddStartup(StartupFlavor::File, MUVoiceMap::Mode::None);
        Check(Setup.Events.size() == 1 && Setup.Events[0].Message == Solo.Events[0].Message,
            "default hardware setup leaves the file alone");
        Setup = Solo;
        Setup.AddStartup(StartupFlavor::File, MUVoiceMap::Mode::Basic);
        Check(Setup.Events.size() == 2 && Setup.Events[0].SysEx == FileMap && Setup.Events[0].Port == 0,
            "MU Basic works independently without resetting the synth or using an idle port");
        for (auto Flavor : {StartupFlavor::GM, StartupFlavor::GM2})
        {
            Setup = Solo;
            Setup.AddStartup(Flavor, MUVoiceMap::Mode::None);
            Check(Setup.Events.size() == 2 && Setup.Events[0].SysEx == (Flavor == StartupFlavor::GM ? GM : GM2),
                "GM choices send only the selected reset");
        }
        uint8_t MapNumber = 0;
        for (auto Flavor : {StartupFlavor::SC55, StartupFlavor::SC88, StartupFlavor::SC88Pro, StartupFlavor::SC8820})
        {
            ++MapNumber;
            Setup = Solo;
            Setup.AddStartup(Flavor, MUVoiceMap::Mode::None);
            Check(Setup.Events.size() == 18 && Setup.Events[0].SysEx == ResetGS && Setup.Events.back().IsNote() &&
                Setup.Events.back().Seconds == GSStartupSeconds && Setup.Duration == Solo.Duration + GSStartupSeconds,
                "Sound Canvas setup sends GS reset, 16 part maps, then the file");
            for (uint8_t Part = 0; Part < 16; ++Part)
            {
                const auto & Map = Setup.Events[1 + Part].SysEx;
                const uint8_t Address = 0x40 + (Part == 9 ? 0 : Part < 9 ? Part + 1 : Part);
                const uint8_t Checksum = (128 - ((0x40 + Address + 1 + MapNumber) & 0x7F)) & 0x7F;
                Check(Setup.Events[1 + Part].SettleAfterSend && Map == std::vector<uint8_t>({0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, Address, 1, MapNumber, Checksum, 0xF7}),
                    "each Sound Canvas map has the correct part address and checksum");
            }
        }

        Clock Time;
        Check(!Time.IsFresh(0), "clock starts inactive");
        Time.Update(5, 10);
        Check(Time.IsFresh(10.05) && std::abs(Time.Position(10.05) - 5.05) < 0.000001, "clock follows transport anchor");
        Check(!Time.IsFresh(10.101), "stale transport cannot run indefinitely");
        Check(!Time.IsFresh(9), "backward host clock rejected");
        Time.Update(std::numeric_limits<double>::quiet_NaN(), 10);
        Check(!Time.IsFresh(10), "invalid position rejected");
        bool Rejected = false;
        Song.Devices[0].clear();
        try { Song.Validate(); } catch (...) { Rejected = true; }
        Check(Rejected, "no default MIDI mapper fallback");
        std::cout << "External MIDI timeline regressions passed\n";
        return 0;
    }
    catch (const std::exception & Error)
    {
        std::cerr << Error.what() << '\n';
        return 1;
    }
}
