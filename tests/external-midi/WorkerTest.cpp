#include "../../Players/ExternalMIDI/Worker.h"
#include <functional>
#include <iostream>

using namespace ExternalMIDI;

static std::mutex Mutex;
static std::condition_variable Changed;
static std::vector<Event> Messages;
static std::vector<std::wstring> Destinations;
static std::vector<double> SentAt;
static std::vector<std::wstring> Closed;
static unsigned Opens = 0, Closes = 0, Silences = 0;
static bool FailOpen = false, BlockDump = false, InDump = false;
static std::wstring Unavailable;

static void Check(bool Value, const char * Name)
{
    if (!Value) throw std::runtime_error(Name);
}

static void Wait(const std::function<bool()> & Predicate)
{
    std::unique_lock<std::mutex> Lock(Mutex);
    Check(Changed.wait_for(Lock, std::chrono::seconds(3), Predicate), "worker timed out");
}

class RecordingPort
{
public:
    ~RecordingPort() { Close(); }
    void Open(const std::wstring & Name)
    {
        std::lock_guard<std::mutex> Lock(Mutex);
        if (FailOpen || Name == Unavailable)
            throw std::runtime_error("Mock port unavailable");
        _Name = Name;
        _Open = true;
        ++Opens;
        Changed.notify_all();
    }
    void Close()
    {
        std::lock_guard<std::mutex> Lock(Mutex);
        if (!_Open) return;
        _Open = false;
        ++Closes;
        Closed.push_back(_Name);
        Changed.notify_all();
    }
    void Silence()
    {
        std::lock_guard<std::mutex> Lock(Mutex);
        ++Silences;
        Changed.notify_all();
    }
    bool Send(const Event & Item, const std::function<bool()> & Cancelled)
    {
        if (Cancelled()) return false;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            if (!Item.SysEx.empty() && BlockDump)
            {
                InDump = true;
                Changed.notify_all();
            }
        }
        if (!Item.SysEx.empty() && BlockDump)
        {
            const auto Deadline = Now() + 2;
            while (!Cancelled() && Now() < Deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return false;
        }
        if (Cancelled()) return false;
        std::lock_guard<std::mutex> Lock(Mutex);
        Messages.push_back(Item);
        Destinations.push_back(_Name);
        SentAt.push_back(Now());
        Changed.notify_all();
        return true;
    }

private:
    bool _Open = false;
    std::wstring _Name;
};

int main()
{
    try
    {
        const auto Song = std::make_shared<Sequence>(Sequence{"test.mid", 0, {L"Test port", L"Secondary"}, 10, {
            {0, 0x000005C0, {}}, {0, 0x00643C90, {}}, {5, 0x00003C80, {}}
        }});
        Worker<RecordingPort> Player;
        Worker<RecordingPort>::Request State{Song, 1, Now() - 1, false, 1};
        Player.Update(State);
        Wait([] { return Silences >= 2; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Messages.empty(), "stale initial clock must not chase or sound notes");
        }
        State.Updated = Now();
        Player.Update(State);
        Wait([] { return Messages.size() >= 2; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Messages[0].Message == 0x000005C0 && Messages[1].Message == 0x00643C90, "fresh clock restores program before note");
        }
        State.Paused = true;
        ++State.Epoch;
        Player.Update(State);
        Wait([] { return Closes == 1; });
        size_t Count;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Count = Messages.size();
        }
        State.Position = 6;
        State.Updated = Now();
        Player.Update(State);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Messages.size() == Count && Opens == 1, "single-port playback ignores configured secondary and does not reopen while paused");
        }
        State.Paused = false;
        ++State.Epoch;
        State.Updated = Now();
        Player.Update(State);
        Wait([&] { return Messages.size() > Count; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Messages.back().Message == 0x000005C0, "seek beyond note-off does not resurrect note");
            Count = Messages.size();
        }
        State.Song = std::make_shared<Sequence>(Sequence{"next.mid", 0, {L"Other port"}, 2, {
            {0, 0x00000CC0, {}}, {0, 0x00644090, {}}
        }});
        State.Position = 0;
        State.Updated = Now();
        ++State.Epoch;
        Player.Update(State);
        Wait([&] { return Messages.size() >= Count + 2; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Closes == 2 && Messages[Count].Message == 0x00000CC0 && Messages[Count + 1].Message == 0x00644090, "track change closes old output before new events");
        }
        Player.Stop();
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Opens == Closes, "shutdown releases all output handles");
            BlockDump = true;
        }
        Worker<RecordingPort> DumpPlayer;
        Worker<RecordingPort>::Request Dump{std::make_shared<Sequence>(Sequence{"dump.mid", 0, {L"Test port"}, 2, {
            {0, 0, {0xF0, 0x7E, 0x7F, 9, 1, 0xF7}}, {0, 0x00644390, {}}
        }}), 0, Now(), false, 1};
        DumpPlayer.Update(Dump);
        Wait([] { return InDump; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Count = Messages.size();
        }
        Dump.Paused = true;
        ++Dump.Epoch;
        DumpPlayer.Update(Dump);
        DumpPlayer.Stop();
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Messages.size() == Count && Opens == Closes, "cancelled dump cannot emit following note");
            BlockDump = false;
            FailOpen = true;
        }
        Worker<RecordingPort> ErrorPlayer;
        Dump.Paused = false;
        Dump.Epoch = 42;
        Dump.Updated = Now();
        ErrorPlayer.Update(Dump);
        std::pair<uint64_t, std::string> Error;
        const auto Deadline = Now() + 3;
        do
        {
            Error = ErrorPlayer.TakeError();
            if (!Error.second.empty()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (Now() < Deadline);
        Check(Error.first == 42 && Error.second == "Primary output: Mock port unavailable", "error belongs to exact transport generation");
        ErrorPlayer.Stop();

        auto DualSong = std::make_shared<Sequence>(Sequence{"dual.mid", 0, {L"Primary", L"Secondary"}, 8, {
            {0, 0x000005C0, {}, 0},
            {0, 0, {0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0, 0x7F, 0, 0x41, 0xF7}, 1, true},
            {0, 0x00000CC0, {}, 1},
            {0, 0x00643C90, {}, 0},
            {0, 0x00443C90, {}, 1},
            {4, 0x00003C80, {}, 0},
            {5, 0x00003C80, {}, 1}
        }});
        DualSong->Validate();
        Worker<RecordingPort> DualPlayer;
        unsigned Before;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            FailOpen = false;
            Before = Closes;
            Count = Messages.size();
        }
        Worker<RecordingPort>::Request Dual{DualSong, 0, Now(), false, 1};
        DualPlayer.Update(Dual);
        Wait([&] { return Messages.size() >= Count + 5; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Destinations[Count] == L"Primary" && Destinations[Count + 1] == L"Secondary" &&
                Messages[Count + 1].SysEx == DualSong->Events[1].SysEx &&
                Destinations[Count + 3] == L"Primary" && Destinations[Count + 4] == L"Secondary",
                "both outputs receive their own note and unmodified SysEx events in order");
            Check(SentAt[Count + 2] - SentAt[Count + 1] >= SysExSettleSeconds,
                "shared GS reset leaves the receiving synth time to initialize before the next event");
        }
        Dual.Paused = true;
        ++Dual.Epoch;
        DualPlayer.Update(Dual);
        Wait([&] { return Closes >= Before + 2; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Closed[Before] == L"Primary" && Closed[Before + 1] == L"Secondary", "pause closes both outputs");
            Count = Messages.size();
        }
        Dual.Paused = false;
        Dual.Position = 4.5;
        Dual.Updated = Now();
        ++Dual.Epoch;
        DualPlayer.Update(Dual);
        Wait([&] { return Messages.size() >= Count + 4; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Messages.size() == Count + 4 && Messages.back().Message == 0x00443C90 &&
                Destinations.back() == L"Secondary", "seek restores only the output whose note is still held");
        }
        DualPlayer.Stop();

        Worker<RecordingPort> MissingSecondary;
        unsigned SilenceBefore;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Unavailable = L"Secondary";
            Count = Messages.size();
            Before = Closes;
            SilenceBefore = Silences;
        }
        Dual.Position = 0;
        Dual.Updated = Now();
        ++Dual.Epoch;
        MissingSecondary.Update(Dual);
        Wait([&] { return Closes > Before; });
        MissingSecondary.Stop();
        Error = MissingSecondary.TakeError();
        Check(Error.first == Dual.Epoch && Error.second == "Secondary output: Mock port unavailable",
            "second-device failure identifies which output failed");
        Check(Opens == Closes && Messages.size() == Count && Silences == SilenceBefore,
            "missing secondary aborts without sending on primary or leaking a handle");
        auto FourSong = std::make_shared<Sequence>(Sequence{
            "four.mid", 0, {L"Primary", L"Secondary", L"Tertiary", L"Fourth"}, 8, {}
        });
        for (uint8_t Output = 0; Output < 4; ++Output)
            for (uint32_t Channel = 0; Channel < 16; ++Channel)
                FourSong->Events.push_back({0, 0x00643C90 | Channel, {}, Output});
        for (uint8_t Output = 0; Output < 4; ++Output)
            FourSong->Events.push_back({1, 0x00003C80, {}, Output});
        FourSong->Validate();
        Worker<RecordingPort> FourPlayer;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Unavailable.clear();
            Count = Messages.size();
            Before = Closes;
        }
        Worker<RecordingPort>::Request FourState{FourSong, 0, Now(), false, 1};
        FourPlayer.Update(FourState);
        Wait([&] { return Messages.size() >= Count + 64; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            for (size_t Index = 0; Index < 64; ++Index)
                Check(Destinations[Count + Index] == FourSong->Devices[Index / 16] &&
                    (Messages[Count + Index].Message & 0xF) == Index % 16,
                    "all 64 channels reach their own hardware destination");
            Count = Messages.size();
        }
        FourState.Paused = true;
        ++FourState.Epoch;
        FourPlayer.Update(FourState);
        Wait([&] { return Closes >= Before + 4; });
        FourState.Paused = false;
        FourState.Position = 0.5;
        FourState.Updated = Now();
        ++FourState.Epoch;
        FourPlayer.Update(FourState);
        Wait([&] { return Messages.size() >= Count + 64; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Check(Destinations[Count + 63] == L"Fourth" && Messages[Count + 63].Message == 0x00643C9F,
                "seek chases channel 16 on the fourth output");
        }
        FourPlayer.Stop();

        auto StartupSong = std::make_shared<Sequence>(*FourSong);
        StartupSong->AddStartup(StartupFlavor::XG, MUVoiceMap::Mode::Basic);
        StartupSong->Validate();
        Worker<RecordingPort> SetupPlayer;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Count = Messages.size();
        }
        FourState.Song = StartupSong;
        FourState.Position = 0;
        const auto Start = Now();
        ++FourState.Epoch;
        do
        {
            FourState.Updated = Now();
            FourState.Position = FourState.Updated - Start;
            SetupPlayer.Update(FourState);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            std::lock_guard<std::mutex> Lock(Mutex);
            if (Messages.size() >= Count + 72) break;
        } while (Now() - Start < 3);
        Wait([&] { return Messages.size() >= Count + 72; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            for (size_t Port = 0; Port < OutputCount; ++Port)
            {
                const size_t Reset = Count + Port;
                const size_t Map = Count + OutputCount + Port;
                const size_t Note = Count + 2 * OutputCount + Port * 16;
                Check(MUVoiceMap::IsSystemReset(Messages[Reset].SysEx) && Messages[Map].SysEx ==
                    std::vector<uint8_t>(MUVoiceMap::BasicMessage.begin(), MUVoiceMap::BasicMessage.end()) &&
                    Destinations[Reset] == FourSong->Devices[Port] && Destinations[Map] == Destinations[Reset] &&
                    Destinations[Note] == Destinations[Reset] && Messages[Note].IsNote(),
                    "hardware ports receive reset, map, then the file in that order");
                Check(SentAt[Map] - SentAt[Reset] >= SysExSettleSeconds,
                    "startup map waits for the hardware reset");
            }
        }
        SetupPlayer.Stop();

        auto GSSong = std::make_shared<Sequence>(Sequence{"gs.mid", 0, {L"Primary"}, 2, {
            {0, 0x00643C90, {}}, {0.2, 0x00643D90, {}}
        }});
        GSSong->AddStartup(StartupFlavor::SC8820, MUVoiceMap::Mode::None);
        GSSong->Validate();
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Count = Messages.size();
        }
        Worker<RecordingPort> GSPlayer;
        const auto GSStart = Now();
        Worker<RecordingPort>::Request GSState{GSSong, 0, GSStart, false, 1};
        do
        {
            GSState.Updated = Now();
            GSState.Position = GSState.Updated - GSStart;
            GSPlayer.Update(GSState);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            std::lock_guard<std::mutex> Lock(Mutex);
            if (Messages.size() >= Count + 19) break;
        } while (Now() - GSStart < 3);
        Wait([&] { return Messages.size() >= Count + 19; });
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            for (size_t Index = 1; Index <= 16; ++Index)
                Check(SentAt[Count + Index] - SentAt[Count + Index - 1] >= SysExSettleSeconds,
                    "consecutive Roland hardware setup writes have time to settle");
            Check(Messages[Count + 17].IsNote() && Messages[Count + 18].IsNote() &&
                SentAt[Count + 18] - SentAt[Count + 17] >= 0.15,
                "paced setup preserves the interval between the opening notes");
        }
        GSPlayer.Stop();

        Worker<RecordingPort> MissingFourth;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            Unavailable = L"Fourth";
            Count = Messages.size();
            Before = Closes;
            SilenceBefore = Silences;
        }
        FourState.Position = 0;
        FourState.Updated = Now();
        ++FourState.Epoch;
        MissingFourth.Update(FourState);
        Wait([&] { return Closes >= Before + 3; });
        MissingFourth.Stop();
        Error = MissingFourth.TakeError();
        Check(Error.first == FourState.Epoch && Error.second == "Fourth output: Mock port unavailable",
            "fourth-device failure identifies the missing output");
        Check(Opens == Closes && Closes == Before + 3 && Messages.size() == Count && Silences == SilenceBefore,
            "failure opening the fourth output releases the other three without sending MIDI");
        std::cout << "External MIDI worker lifecycle regressions passed (recording sink only)\n";
        return 0;
    }
    catch (const std::exception & Error)
    {
        std::cerr << Error.what() << '\n';
        return 1;
    }
}
