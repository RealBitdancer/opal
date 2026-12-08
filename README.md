# opal

[![Windows](https://github.com/RealBitdancer/opal/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/RealBitdancer/opal/actions/workflows/windows.yml)
[![Linux](https://github.com/RealBitdancer/opal/actions/workflows/linux.yml/badge.svg?branch=main)](https://github.com/RealBitdancer/opal/actions/workflows/linux.yml)
[![macOS](https://github.com/RealBitdancer/opal/actions/workflows/macos.yml/badge.svg?branch=main)](https://github.com/RealBitdancer/opal/actions/workflows/macos.yml)
[![Android](https://github.com/RealBitdancer/opal/actions/workflows/android.yml/badge.svg?branch=main)](https://github.com/RealBitdancer/opal/actions/workflows/android.yml)
[![iOS](https://github.com/RealBitdancer/opal/actions/workflows/ios.yml/badge.svg?branch=main)](https://github.com/RealBitdancer/opal/actions/workflows/ios.yml)
[![Live demo](https://img.shields.io/badge/demo-live-brightgreen)](https://realbitdancer.github.io/opal/?play=1)

A feature-complete YMF262 (OPL3) FM synthesis core in C11, with OPL2 compatibility
mode, a small API, and a permissive license.

**Want to hear it?** Try the [live web demo](https://realbitdancer.github.io/opal/?play=1). It runs in
your browser as WebAssembly, no build needed.

[![Click to open the live web demo](examples/web/img/web-player.gif)](https://realbitdancer.github.io/opal/?play=1)

*Click the preview or the link above to open the player.*

## About

opal emulates the Yamaha YMF262, better known as the OPL3, including the OPL2 compatibility
mode that runs YM3812 software. These are the chips that powered the AdLib and Sound
Blaster cards, and through them most of the music in DOS games and trackers. The name and
the output resampler come from Opal, the public-domain emulator Shayde of Reality wrote
for Reality Adlib Tracker 2. Everything else is written from scratch.

Feature-complete means the registers that shape outputs A and B, the chip's main stereo
pair. The core implements two- and four-operator FM, all eight waveforms, the tremolo and
vibrato LFOs, percussion mode with its noise generator, and the timers with their status
register. Register 08 bit 7 (CSW on the YM3812) is unused on the YMF262, and opal leaves
it unused. The OPL2 waveform select enable bit is stored and ignored, because the YMF262
ignores that one too. NEW (register 105h bit 0) is live: while it is clear, writes to the
second register array land in the first (except 105h itself), waveforms are limited to
0-3, and C0h writes turn on both speakers. Changing NEW leaves earlier writes as they are,
except the last operator or channel register. That one is stored again, so its waveform
or speaker bits follow the new mode. All 18 channels keep playing, and four-operator
pairs follow register 104h alone.

## Accuracy

The reference is the chip, quirks included. On the points below,
[YMF262-LLE](https://github.com/nukeykt/YMF262-LLE) (a model of the chip's silicon) and
[Nuked-OPL3](https://github.com/nukeykt/Nuked-OPL3) 1.8 disagree, and opal follows
YMF262-LLE. The rest of the native 49716 Hz path matches Nuked-OPL3 1.8 with those same
corrections applied.

- Compatibility mode (NEW clear) works as described above.
- The second channel of a four-operator pair takes pitch and key-on from the first for as
  long as 104h pairs them. Its own values return when the pair is split.
- Each operator of a four-operator voice passes through its own channel's speaker bits.
- Note select (08h bit 6) and tremolo depth (BDh bit 7) take effect at once.
- Some channel registers answer at a second address. A9h, B9h, and C9h, and AAh, BAh,
  and CAh, write channels 7 and 8. CCh, CDh, and CEh, from either register array, write
  the feedback of channels 3, 4, and 5. They also write a second copy of the connection
  bit, which a four-operator pair reads. When that copy and the channel's own bit differ,
  the pair uses a fifth routing. Operators 1, 2, and 3 run in a chain, and operators 3
  and 4 are both heard.
- Any write below 20h stores the last operator or channel register a second time. A 105h
  write that changes NEW therefore applies that register's waveform or speaker bits again,
  under the new mode.
- The sounding half of waveforms 4 and 5 is exactly waveform 0 or 2 at twice the speed.
  Nuked-OPL3 is one table entry off on the falling half of each lobe.
- In rhythm mode the hi-hat and tom operators stop updating the feedback memory they share
  with channels 16 and 17. The feedback of those two channels then reads their output two
  and four samples back instead of one and two.
- The noise generator steps once every two operator slots, 18 times per sample.
- The left output is summed after operator slot 32 and the right after slot 14, counting
  the 36 slots from 0. Operators in slots 0 to 14 and 33 to 35 therefore reach the left
  one sample after the right. Reproducing the quirk is cheaper than explaining its
  absence.

The test registers (01h and 101h) and outputs C and D (C0h bits 6 and 7) are not
emulated. A cold start can still disagree with the chip by a sample or two on the
envelope timer, the tremolo LFO, and the noise generator phase. Those starting points
follow Nuked-OPL3 1.8 and do not change the steady-state sound.

## Building

You need CMake 3.23 or newer and a C11 compiler. Presets exist for Windows (MSVC, Clang,
and MinGW in 32- and 64-bit), Linux (GCC), and macOS (Clang). All presets except the
Visual Studio ones use Ninja Multi-Config and expect ninja on PATH. The full list lives
in CMakePresets.json.

    cmake --preset default
    cmake --build --preset debug

On Linux or macOS use the matching presets:

    cmake --preset linux            # or: macos
    cmake --build --preset linux-debug

The result is a static library. Link opal and include include/opal/opal.h. The example
player builds by default. Set -DOPAL_BUILD_EXAMPLES=OFF if you do not want it.

The presets treat warnings as errors. A plain configure does not, unless you pass
-DOPAL_WARNINGS_AS_ERRORS=ON. Pulled into another project with add_subdirectory or
FetchContent, opal builds the library alone, adds no install rules, and leaves the
parent's settings untouched. Link `opal::opal` there, the same name an installed opal
provides.

Three cross presets cover platforms that cannot run the console player. The `android`
preset needs the NDK and `ANDROID_NDK_HOME`, and `ios` needs a macOS host. Both build the
library alone. The `web` preset needs an active Emscripten SDK and builds the browser
player described below.

To install and consume opal from another CMake project, build the configuration you want
and install that one:

    cmake --build --preset release
    cmake --install build/msvc-x64 --config Release --prefix /path/to/prefix
    # In your CMakeLists.txt:
    # find_package(opal 4.0 REQUIRED)
    # target_link_libraries(myapp PRIVATE opal::opal)

## Usage

The public interface is eight functions, declared in `include/opal/opal.h`. The same
header defines `OPAL_VERSION_MAJOR`, `OPAL_VERSION_MINOR`, `OPAL_VERSION_PATCH`, and
the packed `OPAL_VERSION` (`major * 10000 + minor * 100 + patch`). Drive the chip the
way you would drive the real one. Write registers, then read back stereo samples at
whatever rate you asked for.

```c
#include <opal/opal.h>

Opal chip;
opalInit(&chip, 48000);
opalWriteReg(&chip, 0x20, 0x21);
/* set registers, key on, etc */

int16_t left, right;
opalSample(&chip, &left, &right);
```

The instance holds no internal pointers: every cross reference is an index. Copy it,
assign it, memcpy it, or move it freely. A copy is a complete save state and plays on
from the moment it was taken.

Internally the chip always runs at its native 49716 Hz and resamples to the rate passed
to `opalInit` or `opalSetSampleRate`. The resampler interpolates linearly between the two
latest chip samples, so the output trails the chip by two samples, even at 49716 Hz.
The first `opalSample` after `opalInit` or `opalSetSampleRate` does not clock the chip yet.
Writes made before that first clock share the first generated sample. Once the chip is
running, `opalWriteReg` lands on the current chip sample. `opalWriteRegBuffered` queues
writes two chip samples apart. That spacing is an emulator convention, not the chip's bus
timing. When the queue already holds `OPAL_WRITEBUF_SIZE - 1` writes, the oldest one is
applied at once to make room. `opalFlushWriteBuf` applies any queue at once.
`opalPan` adds per-channel panning on top of the chip's own left and right enables
(channel index 0 to 17, or 0 to 8 with bit 8 set for the second bank). `opalReadStatus`
returns the status register, which timer polling code will want. The timers count chip
samples, so they advance only while samples are generated.

## Example player

The bundled `player` streams OPL music to the default audio device through miniaudio. It
reads DRO version 1, HSC, and IMF or WLF files.

```sh
player song.dro
player song.hsc
player song.imf
player --rate 700 song.wlf
```

A few limitations are worth knowing. DRO files must be version 1, meaning the low 16 bits
of the version word at offset 8 are zero. Both the usual 24-byte v1 header and the early
DOSBox 21-byte form (single-byte hardware type, no padding) are accepted. DOSBox writes
registers 00h-04h and 104h without the format's escape and opens each capture with a
register dump. The player detects both. A few unusual files can still be misread. Dual
OPL2 captures play in OPL3 mode with both chips on both speakers. HSC has no
signature, so the player goes by the `.hsc` extension. IMF and WLF are also recognized by
extension, and the replay rate defaults to 560 Hz for `.imf` and 700 Hz for `.wlf`. That
rate is a property of the game rather than of the file, so the `--rate` flag exists for
the exceptions. A type-1 IMF starts with a nonzero 16-bit length. A type-0 file whose
first command is not `00 00` is therefore read as type 1.

HSC playback follows HSC-Tracker HSCOBJ 1.4 / HSCPLAY, not AdPlug. Modules loop at an
order jump or end marker. Stop the player with Ctrl+C. DRO and IMF still end when the
stream runs out.

The player core is format-agnostic. Each format sits behind the small interface in
`player_format.h`, and support for a new one is a single `format_*.c` away.

A full-featured terminal player that uses the opal emulator lives in
[sehnsucht](https://github.com/RealBitdancer/sehnsucht). It has playlists, a tracker
view, and more formats than the bundled example.

### Demo music

The `music` folder holds seven public-domain HSC tracks from HSCDEMO3.EXE, a demo
[Hannes Seifert](https://de.wikipedia.org/wiki/Hannes_Seifert) released in 1992. Only his
own tracks are included, the ones the demo itself
marks independent or public domain. The track list, the attribution, and the reason the
game soundtracks stayed behind are all in [music/README.md](music/README.md).

Point the player at any of them and quote the path, since the names contain spaces:

    player "music/01 Shoot 'em up.hsc"

### Web player

The `examples/web` directory wraps the same core and the same format decoders into a
WebAssembly build with a browser front end, styled after the trackers this music was
written in. The demo plays the bundled tracks one after another and wraps the list.
A click starts at that track. Stop ends playback. The `web` preset builds it
into player.js and player.wasm, and a GitHub Actions workflow deploys it together with
the demo tracks to GitHub Pages on every push to main. The live copy is at
[realbitdancer.github.io/opal](https://realbitdancer.github.io/opal/).

## Coding style

The sources follow project conventions. Allman braces, a brace on every control body, and
no one-line bodies. `.clang-format` enforces all of it.

Naming is uniform across the tree. Types are PascalCase, functions and struct members
are camelCase, macros are SCREAMING_CASE, and the core's public API carries an `opal`
prefix (`opalWriteReg`, `OpalChannel`, `egOut`). Earlier releases kept the public-domain
source's names for upstream diffability. Consistency won. The full rules are in
[CONTRIBUTING.md](CONTRIBUTING.md).

## License

The project's own code is MIT, which covers the emulation core, the C API, the example
player, and the build system. See [LICENSE](LICENSE). The output resampler follows Shayde
of Reality's public-domain Opal. miniaudio is public domain or MIT-0 at your option.
Nothing in the library depends on LGPL code.

Full attribution and the provenance of the ROM tables are in
[THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md). Release history is in
[CHANGELOG.md](CHANGELOG.md). Language bindings: [BINDINGS.md](BINDINGS.md). Security
reports: [SECURITY.md](SECURITY.md). How to contribute: [CONTRIBUTING.md](CONTRIBUTING.md).
