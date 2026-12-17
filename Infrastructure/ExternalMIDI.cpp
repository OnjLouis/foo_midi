#include "pch.h"
#include "ExternalMIDI.h"
#include "Configuration.h"
#include "Resource.h"
#include "../Players/ExternalMIDI/Output.h"
#include "../Players/ExternalMIDI/Worker.h"
#include <sdk/initquit.h>
#include <sdk/play_callback.h>
#include <sdk/playback_control.h>
#include <sdk/popup_message.h>
#include <pfc/string-conv-lite.h>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace ExternalMIDI
{
    static std::mutex RegistryMutex;
    static std::deque<std::shared_ptr<const Sequence>> Registry;

    void Register(std::shared_ptr<const Sequence> Song)
    {
        Song->Validate();
        std::lock_guard<std::mutex> Lock(RegistryMutex);
        for (auto It = Registry.begin(); It != Registry.end();)
            if ((*It)->Path == Song->Path && (*It)->Subsong == Song->Subsong) It = Registry.erase(It);
            else ++It;
        Registry.push_back(std::move(Song));
        // Retain prefetched short files after their decoder has been destroyed,
        // without retaining the user's entire playlist for the application lifetime.
        size_t Bytes = 0;
        for (const auto & Entry : Registry)
            for (const auto & Item : Entry->Events) Bytes += sizeof(Item) + Item.SysEx.size();
        while (Registry.size() > 8 || (Registry.size() > 1 && Bytes > 64 * 1024 * 1024))
        {
            for (const auto & Item : Registry.front()->Events) Bytes -= sizeof(Item) + Item.SysEx.size();
            Registry.pop_front();
        }
    }

    static std::shared_ptr<const Sequence> Find(const char * Path, unsigned Subsong)
    {
        std::lock_guard<std::mutex> Lock(RegistryMutex);
        for (auto It = Registry.rbegin(); It != Registry.rend(); ++It)
            if ((*It)->Path == Path && (*It)->Subsong == Subsong) return *It;
        return {};
    }

    class Transport : public play_callback_static
    {
    public:
        unsigned get_flags() override
        {
            return flag_on_playback_starting | flag_on_playback_new_track | flag_on_playback_stop |
                flag_on_playback_pause | flag_on_playback_seek;
        }

        void Initialize() { _Instance = this; }
        void Shutdown()
        {
            Stop();
            _Worker.Stop();
            _Instance = nullptr;
            std::lock_guard<std::mutex> Lock(RegistryMutex);
            Registry.clear();
        }

        void on_playback_starting(play_control::t_track_command, bool Paused) override
        {
            Stop();
            _State.Paused = Paused;
        }

        void on_playback_new_track(metadb_handle_ptr Track) override
        {
            Stop();
            if (static_cast<PlayerType>(CfgPlayerType.get()) != PlayerType::MCI) return;
            _Track = Track;
            _Timer = SetTimer(nullptr, 0, 20, Timer);
            if (!_Timer) console::print("External MIDI: could not start playback clock.");
        }

        void on_playback_stop(play_control::t_stop_reason) override { Stop(); }
        void on_playback_pause(bool Paused) override
        {
            _State.Paused = Paused;
            ++_State.Epoch;
            _State.Updated = Now();
            _Worker.Update(_State);
        }
        void on_playback_seek(double Position) override
        {
            _State.Position = Position;
            _State.Updated = Now();
            ++_State.Epoch;
            _Worker.Update(_State);
        }
        void on_playback_edited(metadb_handle_ptr) override { }
        void on_playback_dynamic_info(const file_info &) override { }
        void on_playback_dynamic_info_track(const file_info &) override { }
        void on_playback_time(double) override { }
        void on_volume_change(float) override { }

    private:
        void Stop()
        {
            if (_Timer) KillTimer(nullptr, _Timer);
            _Timer = 0;
            _Track.release();
            _State.Song.reset();
            ++_State.Epoch;
            _Worker.Update(_State);
        }

        void Tick()
        {
            const auto Error = _Worker.TakeError();
            if (!Error.second.empty())
            {
                console::formatter() << "External MIDI: " << Error.second.c_str();
                if (Error.first == _State.Epoch)
                {
                    playback_control::get()->stop();
                    popup_message::g_show(Error.second.c_str(), "MIDI output");
                    return;
                }
            }
            if (_Track.is_empty()) return;
            // playback_control is main-thread-only and must not be called from
            // playback callbacks. Sample it here; the worker only sees plain data.
            const auto Playback = playback_control::get();
            metadb_handle_ptr Current;
            if (static_cast<PlayerType>(CfgPlayerType.get()) != PlayerType::MCI ||
                !Playback->get_now_playing(Current) || Current != _Track)
            {
                Stop();
                return;
            }
            if (!_State.Song)
            {
                auto Song = Find(_Track->get_path(), _Track->get_subsong_index());
                if (!Song) return;
                _State.Song = std::move(Song);
                ++_State.Epoch;
            }
            const bool Paused = Playback->is_paused();
            if (_State.Paused != Paused) ++_State.Epoch;
            _State.Paused = Paused;
            _State.Position = Playback->playback_get_position();
            _State.Updated = Now();
            _Worker.Update(_State);
        }

        static void CALLBACK Timer(HWND, UINT, UINT_PTR, DWORD) noexcept
        {
            if (!_Instance) return;
            try { _Instance->Tick(); }
            catch (const std::exception & Error)
            {
                console::formatter() << "External MIDI: " << Error.what();
                _Instance->Stop();
            }
            catch (...) { _Instance->Stop(); }
        }

        static Transport * _Instance;
        UINT_PTR _Timer = 0;
        metadb_handle_ptr _Track;
        Worker<Output> _Worker;
        Worker<Output>::Request _State;
    };

    Transport * Transport::_Instance = nullptr;
    static service_factory_single_t<Transport> TransportFactory;

    class Lifetime : public initquit
    {
    public:
        void on_init() override { TransportFactory.get_static_instance().Initialize(); }
        void on_quit() override { TransportFactory.get_static_instance().Shutdown(); }
    };
    static initquit_factory_t<Lifetime> LifetimeFactory;

    static const std::array<cfg_var_modern::cfg_string *, OutputCount> DeviceSettings = {
        &CfgExternalMIDIDevice, &CfgExternalMIDISecondaryDevice,
        &CfgExternalMIDITertiaryDevice, &CfgExternalMIDIFourthDevice
    };

    OutputDevices LoadOutputDevices()
    {
        OutputDevices Devices;
        for (size_t Index = 0; Index < Devices.size(); ++Index)
            Devices[Index] = pfc::stringcvt::string_wide_from_utf8(DeviceSettings[Index]->get()).get_ptr();
        return Devices;
    }

    void SaveOutputDevices(const OutputDevices & Devices)
    {
        for (size_t Index = 0; Index < Devices.size(); ++Index)
            *DeviceSettings[Index] = pfc::stringcvt::string_utf8_from_wide(Devices[Index].c_str()).get_ptr();
    }

    StartupSettings LoadStartupSettings()
    {
        return {
            StartupSettings::FlavorFromConfig(CfgExternalMIDIStartupFlavor.get()),
            MUVoiceMap::FromConfig(CfgExternalMIDIMUMap.get())
        };
    }

    void SaveStartupSettings(const StartupSettings & Startup)
    {
        CfgExternalMIDIStartupFlavor = static_cast<int>(Startup.Flavor);
        CfgExternalMIDIMUMap = static_cast<int>(Startup.Map);
    }

    static constexpr std::array<int, OutputCount> DeviceControls = {
        IDC_EXTERNAL_MIDI_DEVICE, IDC_EXTERNAL_MIDI_SECONDARY, IDC_EXTERNAL_MIDI_TERTIARY, IDC_EXTERNAL_MIDI_FOURTH
    };

    class DeviceDialog : public CDialogImpl<DeviceDialog>
    {
    public:
        enum { IDD = IDD_EXTERNAL_MIDI };
        DeviceDialog(const OutputDevices & Devices, bool AdaptGS, StartupSettings InitialStartup)
            : Selected(Devices), SplitGS(AdaptGS), Startup(InitialStartup) { }
        OutputDevices Selected;
        bool SplitGS;
        StartupSettings Startup;
        BEGIN_MSG_MAP(DeviceDialog)
            MESSAGE_HANDLER(WM_INITDIALOG, Init)
            COMMAND_ID_HANDLER(IDOK, Accept)
            COMMAND_ID_HANDLER(IDCANCEL, Cancel)
        END_MSG_MAP()

    private:
        LRESULT Init(UINT, WPARAM, LPARAM, BOOL &)
        {
            const auto Devices = EnumerateDevices();
            for (size_t Index = 0; Index < DeviceControls.size(); ++Index)
                Populate(DeviceControls[Index], Index, Devices);
            CheckDlgButton(IDC_EXTERNAL_MIDI_SPLIT_GS, SplitGS ? BST_CHECKED : BST_UNCHECKED);
            for (const wchar_t * Flavor : {L"Do not send (use MIDI file)", L"GM", L"GM2", L"GS SC-55",
                L"GS SC-88", L"GS SC-88 Pro", L"GS SC-8820", L"XG"})
                SendDlgItemMessage(IDC_EXTERNAL_MIDI_FLAVOR, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(Flavor));
            for (const wchar_t * Map : {L"Do not send (use MIDI file)", L"MU80 / Basic", L"MU100 / Native"})
                SendDlgItemMessage(IDC_EXTERNAL_MIDI_MU_MAP, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(Map));
            SendDlgItemMessage(IDC_EXTERNAL_MIDI_FLAVOR, CB_SETCURSEL, static_cast<WPARAM>(Startup.Flavor));
            SendDlgItemMessage(IDC_EXTERNAL_MIDI_MU_MAP, CB_SETCURSEL, static_cast<WPARAM>(Startup.Map));
            CenterWindow(GetParent());
            return TRUE;
        }

        void Populate(int Control, size_t Port, const std::vector<Device> & Devices)
        {
            auto Combo = GetDlgItem(Control);
            auto & Choices = _Choices[Port];
            LRESULT Selection = CB_ERR;
            const auto Add = [&](const std::wstring & Name, const std::wstring & Label)
            {
                const auto Index = Combo.SendMessage(CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(Label.c_str()));
                if (Index < 0) return;
                Choices.push_back(Name);
                if (Name == Selected[Port]) Selection = Index;
            };
            if (Port != 0) Add(L"", L"None");
            for (const auto & Item : Devices) Add(Item.Name, Item.Name);
            if (Selection == CB_ERR && !Selected[Port].empty())
                Add(Selected[Port], Selected[Port] + L" (unavailable)");
            if (Selection != CB_ERR) Combo.SendMessage(CB_SETCURSEL, Selection);
        }

        LRESULT Accept(WORD, WORD, HWND, BOOL &)
        {
            OutputDevices Choices;
            for (size_t Index = 0; Index < DeviceControls.size(); ++Index)
            {
                auto Combo = GetDlgItem(DeviceControls[Index]);
                const auto Selection = static_cast<size_t>(Combo.SendMessage(CB_GETCURSEL));
                if (Selection >= _Choices[Index].size())
                {
                    ::MessageBoxW(m_hWnd, L"Select a primary MIDI output. For the other outputs, select a device or None.", L"MIDI output", MB_OK | MB_ICONINFORMATION);
                    Combo.SetFocus();
                    return 0;
                }
                const auto & Name = _Choices[Index][Selection];
                if (!Name.empty() && std::find(Choices.begin(), Choices.begin() + Index, Name) != Choices.begin() + Index)
                {
                    ::MessageBoxW(m_hWnd, L"Select a different MIDI device for each output you use.", L"MIDI output", MB_OK | MB_ICONINFORMATION);
                    Combo.SetFocus();
                    return 0;
                }
                Choices[Index] = Name;
            }
            Selected = std::move(Choices);
            SplitGS = IsDlgButtonChecked(IDC_EXTERNAL_MIDI_SPLIT_GS) == BST_CHECKED;
            Startup.Flavor = StartupSettings::FlavorFromConfig(SendDlgItemMessage(IDC_EXTERNAL_MIDI_FLAVOR, CB_GETCURSEL));
            Startup.Map = MUVoiceMap::FromConfig(SendDlgItemMessage(IDC_EXTERNAL_MIDI_MU_MAP, CB_GETCURSEL));
            EndDialog(IDOK);
            return 0;
        }
        LRESULT Cancel(WORD, WORD, HWND, BOOL &) { EndDialog(IDCANCEL); return 0; }
        std::array<std::vector<std::wstring>, OutputCount> _Choices;
    };

    bool Configure(HWND Parent, OutputDevices & Devices, bool & SplitGS, StartupSettings & Startup)
    {
        DeviceDialog Dialog(Devices, SplitGS, Startup);
        if (Dialog.DoModal(Parent) != IDOK) return false;
        Devices = std::move(Dialog.Selected);
        SplitGS = Dialog.SplitGS;
        Startup = Dialog.Startup;
        return true;
    }
}
