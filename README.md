
# foo_midi

## Multi-Port Community Build

**MIDI output (external device)** plays through Windows MIDI ports from the
Foobar playlist. In MIDI Player preferences, choose that player and open
Configure. Select a different Windows MIDI device for each output you need:
Primary (Alt+P), Secondary (Alt+S), Tertiary (Alt+T), and Fourth (Alt+F).
Leave unused outputs at None. Apply and restart the track. A single-port file
uses only the primary output.
External output uses the playback clock rather than decoder prefetch and supports
ordered SysEx, pause/resume, seeking and track-change note cleanup. Live Sound
Canvas tests included SysEx-heavy Roland demos and transport changes.

External output supports up to four file ports, with 16 channels per port.
With three or four ports, outputs follow the used file port numbers from
lowest to highest. One- and two-port files keep their existing routing.
External output plays a single pass plus the configured decay time. It does
not render audio into Foobar or use its audio volume, effects or internal MIDI
loops. In external MIDI **Configure**, use **Startup flavor** (Alt+L) to send a
GM, GM2, XG or Sound Canvas GS setup and **MU map** (Alt+M) to select Yamaha
Basic or Native. These hardware settings are independent of the software
player's settings and both default to sending no extra SysEx. Only outputs
used by the song receive the setup. A later file reset can change the startup
flavor, and an explicit map in the file can change the MU map.
Conversion and ReplayGain require a software player. A missing or ambiguous
output fails rather than falling back to another device. SysEx goes unmodified
to its assigned port. For two-port files, **Adapt Roland GS for separate synths**
can copy recognized shared GS settings and redirect alternate-group writes.
Files with three or four ports send the original SysEx bytes. Seeking restarts held
notes and can replay large state dumps; it is not sample-accurate audio seeking.

This community fork adds multi-port routing for Yamaha and Roland MIDI files,
including four-port VST playback and destination-aware SysEx routing. It is
based on stuerp/foo_midi 3.2.3.0, with upstream credits and licenses preserved.
It is not an official upstream release or a hardware emulator.

**Download:** [Community releases](https://github.com/OnjLouis/foo_midi/releases).
Choose `foo_midi.fb2k-component`, not GitHub's source-code ZIP. One component
package supports both 32-bit and 64-bit foobar2000. Version 3.2.3.3 is the first
public preview; feedback on additional files, hosts and systems is welcome.

See the [HTML guide](docs/Multi-Port-Community-Build.html) for installation,
updates and limitations, or [technical notes](docs/Yamaha-MIDI-Ports.md).
[Report a community-build issue](https://github.com/OnjLouis/foo_midi/issues)
with the component version, player backend, plugin and reproducible MIDI case.
Do not upload ROMs or other files you do not have permission to share.

The optional software **MU map** preference sends nothing (the default), MU80 / Basic,
or MU100 / Native. Starting with 3.2.3.10, it works with compatible CLAP
instruments as well as VST. The map is independent of Flavor and applies at
playback startup, after a backward seek resets the player, and after recognized
MIDI system resets. Explicit voice-map messages
in a MIDI file remain effective. This selects a compatible MU instrument's
voice map; it does not emulate an MU80 or change the instrument's effects.

[foo_midi](https://github.com/stuerp/foo_midi/releases) is a [foobar2000](https://www.foobar2000.org/) component that adds playback of MIDI files to foobar2000.

It is based on [foo_midi](https://gitlab.com/kode54/foo_midi) by [kode54](https://gitlab.com/kode54).

## Features

- Decodes General MIDI files (.MID, .MIDI, .RMI, .KAR) and several MIDI based formats. (.MIDS, .MDS, .HMI, .HMP, .MUS, .XMI, .XFM, .LDS, .RCP, .R36, .G18, .G36, .XMF/.MXMF, .MMF).
- Supports several synthesizers, several of which do not require any additional files to play back music. The bundled synthesizers which do not require additional files may sound rather basic, though.
- Supports FluidSynth SoundFont (.sf2) based synthesizer, including support for the newer compressed format. (.sf3). SoundFonts may be loaded in a simple, or even complex setup, using either basic .sflist text files encoded in UTF-8 format, but for now, it only supports a bare list of files.
- Supports 32 and 64-bit VST instruments.
- Supports dark mode.

## Requirements

- [foobar2000](https://www.foobar2000.org/download) v2.0 or later (32 or 64-bit). ![foobar2000](https://www.foobar2000.org/button-small.png)
- Tested on Microsoft Windows 10 and later.

## Getting started

- Double-click `foo_midi.fb2k-component`.

or

- Import `foo_midi.fb2k-component` into foobar2000 using the "*File / Preferences / Components / Install...*" menu item, then restart foobar2000.

The community build replaces the existing `foo_midi` component; it is not a
second component to load alongside it. Keep a backup of your profile and old
component before replacing it. Updates to this fork are downloaded manually
from its community release page; the upstream component catalogue does not
update this fork. Installing an upstream build can replace its routing changes.

## Usage

You can find the user guide [here](docs/README.md).

## Developing

### Requirements

To build the code you need:

- [Microsoft Visual Studio 2022 Community Edition](https://visualstudio.microsoft.com/downloads/) or later
- [foobar2000 SDK](https://www.foobar2000.org/SDK) 2025-03-07
- [Windows Template Library (WTL)](https://github.com/Win32-WTL/WTL) 10.0.10320

The following libraries are included in the code:

- [BASS](https://www.un4seen.com/) 2.4.17
  - [BASSFLAC](https://www.un4seen.com/) 2.4.5.5
  - [BASSMIDI](https://www.un4seen.com/) 2.4.15.3
  - [BASSWV](https://www.un4seen.com/) 2.4.7.4
  - [BASSOPUS](https://www.un4seen.com/) 2.4.3.0
  - [BASSMPC](https://www.un4seen.com/) 2.4.1.2
- [FluidSynth](https://github.com/FluidSynth/fluidsynth/) 2.4.7
- [LibADLMIDI](https://github.com/Wohlstand/libADLMIDI) 1.6.1, Yamaha YMF262 and CT1747 (OPL3)
- [LibOPNMIDI](https://github.com/Wohlstand/libOPNMIDI) 1.6.1, Yamaha YM2612 (OPN2), Yamaha YM2608 (OPNA), Yamaha YM3438 (OPN2C) and YMF276 (OPN2L).
- [LibEMIDI](https://github.com/Wohlstand/libEDMIDI), Yamaha (OPLL), PSG and SCC
- [LibMT32Emu](https://github.com/munt/munt) 2.7.2, Roland MT-32, CM-32L and LAPC-I synthesiser modules
- [Nuked-OPL3](https://github.com/nukeykt/Nuked-OPL3), Yamaha YMF262 and CT1747 (OPL3)
- [zlib](https://www.zlib.net/) 1.3.1

To create the deployment package you need:

- [PowerShell 7.2](https://github.com/PowerShell/PowerShell) or later

### Setup

Create the following directory structure:

    3rdParty
        WTL10_10320
    bin
    bin.x86
    foo_midi
    out
    sdk

- `3rdParty/WTL10_10320` contains [Windows Template Library (WTL)](https://github.com/Win32-WTL/WTL).
- `bin` contains a portable version of foobar2000 64-bit for debugging purposes.
- `bin/x86` contains a portable version of foobar2000 32-bit for debugging purposes.
- `foo_midi` contains the [Git](https://github.com/stuerp/foo_midi) repository.
- `out` receives a deployable version of the component.
- `sdk` contains the [foobar2000 SDK](https://www.foobar2000.org/SDK).

Issue the following commands:

> git clone --recurse [https://github.com/stuerp/foo_midi](https://github.com/stuerp/foo_midi)  
> cd foo_midi  
> git submodule update --recursive --init

### Building

Open `foo_midi.sln` with Visual Studio and build the solution.

### Packaging

To create the component first build the x64 configuration and next the x86 configuration.

## Change Log

v3.2.3.0, 2025-10-04

- New: *Gain* setting for Secret Sauce. It works the same with BASS MIDI. Positive values increase the volume, negative values decrese the volume. The valid range is -1.0 (Silence) to 2.0. Default is 0.0 (No gain). Beware that clipping will occur if you set the value too high.
- New: The VSTi&nbsp;Plug&#8209;Ins setting can contain multiple paths separated by a pipe (|) character (e.g. "c:\VSTi\x86|d:\VSTi\x64"). Make sure there are no unwanted spaces at the beginning or end of the path names.
- Fixed: The preferences dialog accepts negative BASS MIDI gain values. The valid range is -1.0 (Silence) to 2.0. This already worked for JSON soundfont lists.
- Improved: Soundfonts in a JSON soundfont list that not specify their own gain value will also use the gain value from the preferences. Soundfonts in a text soundfont list ignore this value since they have no way to override it.

You can read the full history [here](docs/History.md).

## Acknowledgements / Credits

- Peter Pawlowski for the [foobar2000](https://www.foobar2000.org/) audio player. ![foobar2000](https://www.foobar2000.org/button-small.png)
- [kode54](https://gitlab.com/kode54/) for the original [foo_midi](https://gitlab.com/kode54/foo_midi) component.
- [Un4seen Developments](https://www.un4seen.com/) for the BASS audio library.
- [Munt](https://github.com/munt/munt/) for a multi-platform software synthesiser emulating pre-GM MIDI devices such as the Roland MT-32, CM-32L, CM-64 and LAPC-I.
- [Alexey Khokholov (Nuke.YKT)](http://nukeykt.retrohost.net/) for [Nuked OPL3](https://github.com/nukeykt/Nuked-OPL3).
- [Vitaly Novichkov](https://github.com/Wohlstand) for [libADLMIDI](https://github.com/Wohlstand/libADLMIDI), [libOPNMIDI](https://github.com/Wohlstand/libOPNMIDI) and [libEDMIDI](https://github.com/Wohlstand/libEDMIDI).
- [Mitsutaka Okazaki](https://github.com/Wohlstand/scc) for Emu de MIDI.
- [arch21](https://hydrogenaud.io/index.php?action=profile;u=123058) for testing and pointing me in the right direction with Secret Sauce and SF3 SoundFonts.
- Tom Moebert for [FluidSynth](https://www.fluidsynth.org/).
- [Valley Bell](https://github.com/ValleyBell) for [MidiConverters](https://github.com/ValleyBell/MidiConverters).
- [Jean-loup Gailly](http://gailly.net/) and [Mark Adler](http://en.wikipedia.org/wiki/Mark_Adler) for [zlib](https://www.zlib.net/).
- [Spessasus](https://github.com/spessasus) for testing, advice and [SpessaSynth](https://github.com/spessasus/SpessaSynth).
- [Zoltán Bacskó](https://github.com/Falcosoft) for testing, advice and [MIDI Player](https://www.vogons.org/viewtopic.php?f=5&t=48207).
- [Murachue](https://murachue.sytes.net/web/) for [MMFTool](https://murachue.sytes.net/web/softlist.cgi?mode=desc&title=mmftool).
- [yuno (Yoshio Uno)](yuno@users.sourceforge.jp) for [fmmidi](http://milkpot.sakura.ne.jp/fmmidi/).
- [John Novak](https://github.com/johnnovak) for [Nuked-SC55-CLAP](https://github.com/johnnovak/Nuked-SC55-CLAP).

## Links

ðŸŒ Home page: [https://github.com/stuerp/foo_midi](https://github.com/stuerp/foo_midi)  
ðŸŒ Issue tracker: [https://github.com/stuerp/foo_midi/issues](https://github.com/stuerp/foo_midi/issues)  
ðŸŒ Issue tracker: [https://github.com/stuerp/foo_midi/issues](https://github.com/stuerp/foo_midi/issues)  

## License

![License: MIT](https://img.shields.io/badge/license-MIT-yellow.svg)
