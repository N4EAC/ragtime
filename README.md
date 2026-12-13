# Ragtime macOS

A plain, friendly chat and file-transfer client for
[Data2G](https://github.com/arodland/Data2G), the HF data modem by Andrew
Rodland, KC2G. Ragtime is a sibling of
[Glissando](https://github.com/baitisj/glissando), Jeff Baitis' (AG7EW)
chirp-mode chat app, and is named for the same musical family and for the
ragchew.

Ragtime helps you keep in touch. Every burst it hears teaches it when,
and on which band, each of your friends gets through, so it can tell you
who is likely around now, and the best time of day to check in to the
D2G net to find them.

This is the macOS edition based on [upstream Ragtime](https://github.com/baitisj/ragtime),
with our native macOS improvements and an **external Soft TNC**. It does not
contain, start, or bundle a Data2G modem. The separately maintained
[bundled edition](https://github.com/N4EAC/ragtime-data2g) remains available.

[Download Ragtime macOS 0.6.0 beta 1](https://github.com/N4EAC/ragtime/releases/tag/macos-v0.6.0-beta.1)
— Apple Silicon, macOS 27 or later.

![Ragtime macOS main window](docs/screenshots/ragtime-macos-main.png)

## Current build — 2026-12-12

Includes upstream Ragtime **0.6.0-beta** (`a26e635`) and Sotto `d98494b`.
The Soft TNC edition contains no modem and works with an external Data2G beta3
host. Data2G beta3 cannot communicate on air with beta1/beta2.

Built-in Mac microphones and speakers recover from stale saved radio exclusions;
active radio audio remains excluded. The editable frequency field and TextEdit
list action are retained alongside upstream's bandwidth presets, QSY/QRT,
antenna tuner, languages, phone/desktop and local control socket improvements.
All three plugins, independent settings, logs, icons and About details remain.

[Changelog](CHANGELOG.md)

## Included Ragtime Prop

Ragtime Prop 0.1.13 adds a native **Propagation** tab with live KC2G MUF/NVIS
charts, map navigation, station overlays and path estimates. The renderer is
included with the private Python runtime. Internet is required; this add-on
does not transmit or tune the radio. Manage it under **Settings > Plugins**.
See [integration and attribution](docs/RAGTIME-PROP-MACOS.md).

## Included pixelQSO

pixelQSO 0.3.4 adds a native image-card gallery, send/receive and Contacts
archive support alongside Radio Arcade. It uses the included private Python;
the optional standalone pixelQSO editor is installed separately. Manage either
plugin under **Settings > Plugins**. Existing plugin Off choices and saved
data are retained. Each Ragtime edition has its own bridge ports and receive
cache, so they can run together. See [integration notes](docs/PIXELQSO-MACOS.md).

## Included Radio Arcade

Radio Arcade 0.3.3 (`6f7b89e`) is included with a private Python 3.13 runtime;
no separate Python or Qt installation is needed for its native Ragtime tabs.
It starts with Ragtime; select **Radio Arcade** to open its game lobby.
Switch it off under **Settings > Plugins**. User-installed plugins take
precedence over the copy in the app, and saved game data stays in this
edition's own data folder. Experimental Hand-discovery tests have known
upstream failures; native tabs and standard game integration are validated.

The suite uses Sotto `d98494b`; changes since `da438c7` affect watermark tools,
not the speech codec. The bundled modem is Data2G **1.0.0-beta1**, protocol 16.
It cannot communicate on air with official Data2G 0.6.x (protocol 15).
Previous builds labelled 0.6.0 at development commit `770c594` also used
protocol 16; the version label alone did not identify their wire format.

## Set up the Soft TNC

1. Start Data2G separately, locally or on another computer.
2. Open **Settings > Station** and enter your callsign and locator.
3. Open **Settings > Soft TNC** and set the modem address and ports:

   | Setting | Data2G default |
   |---|---|
   | Address | `127.0.0.1` |
   | KISS port | `8100` |
   | Command port | `8300` |
   | Session data port | command port + 1 (`8301`) |

![External Data2G Soft TNC settings](docs/screenshots/ragtime-macos-soft-tnc.png)

4. Configure radio audio and PTT in the external modem. Configure optional
   frequency readback/tuning under **Settings > Rig** in Ragtime.

Keep the KISS, command and session data ports distinct. Only one client
should control the same external modem. Running the bundled and external
editions together is supported with separate modem ports and audio devices.

## Ragtime 0.6.0 integration

Includes upstream optional PSKReporter spotting (off by default), plugin layers
and interactions on Globus, and burst scheduling measured from PTT-off.
See [spotting](docs/PSKREPORTER.md) and [plugins](docs/PLUGINS.md).
Our macOS frequency controls, persistent Clear, logs and separate app settings
remain available. The bundled edition includes Data2G 1.0.0-beta3 HF and its monitor;
the standalone edition connects to an external Soft TNC.

## Preserved macOS features

- Native Core Audio microphone/speaker selection and Ear input.
- Voice messages through the separately licensed sotto codec libraries.
- Hamlib and rigctld integration, including bundled rigctl/rigctld tools.
- Editable CAT frequency field: `7100` means 7.100 MHz; Enter tunes,
  Escape restores readback, and CAT polling preserves an unsent edit.
- Editable preset file with per-frequency comments and stable popup width.
- Persistent Clear controls, Recent Work, and session logs with a folder menu.
- Modeless picture preview, About component revisions, and plain MIT credit text.
- Blue Earth icon and short startup animation, with Reduce Motion support.

There are no built-in modem audio/TCI controls or built-in constellation/
decode monitor. The external modem owns those facilities.

## Separate installation and settings

The app is **Ragtime macOS.app**, with bundle identifier
`io.github.n4eac.ragtime.macos`. Settings, frequency lists, message history
and logs are separate from the bundled app: data is kept under
`~/Library/Application Support/RagtimeMacOS/`. Settings are not copied
from or written back to the bundled edition. `--config PATH` remains
available for a separate test configuration.

## Modem compatibility

**External Data2G** is the supported protocol. Ragtime uses Data2G-specific
broadcast-group, mode and acknowledgment commands in addition to its
KISS and VARA-style command/data sockets.

Mercury and MODEM73 are candidates for follow-up adapters. Mercury has
VARA-style command/data sockets and a KISS broadcast port, but lacks
Data2G's group/ACKMODE extensions. MODEM73 has standard KISS on port 8001
and a length-prefixed JSON control API on 8073. Selecting their ports
alone does not make the current Data2G transport compatible. These modems
are not advertised as working profiles in this build. Both radio ends
must use a compatible modem and application protocol.

Sources: [Mercury TNC interface](https://github.com/Rhizomatica/mercury/blob/mercuryv2/docs/TNC.md),
[MODEM73 quickstart](https://modem73.app/quickstart.html).

## Build on macOS

Apple Silicon, macOS 27 or later. Install dependencies:

```sh
brew install cmake ninja pkg-config wxwidgets hamlib openjpeg webp libheif
bash packaging/macos/build-macos.sh
```

The build recipe builds the pinned sotto libraries first, then configures
Ragtime. No Data2G checkout or Qt installation is needed. Build output is
`build-macos/app/Ragtime macOS.app`. To prepare an app for another computer:

```sh
ditto 'build-macos/app/Ragtime macOS.app' 'dist/Ragtime macOS.app'
bash packaging/macos/deploy.sh 'dist/Ragtime macOS.app'
```

The app is ad hoc signed; it is not notarized by Apple.

```sh
ctest --test-dir build-macos --output-on-failure
```

Linux and Windows source support follows upstream; this edition's packaged
build and independent settings are for macOS.

## Licence and credits

Ragtime is MIT licensed; see [LICENSE](LICENSE). Original Ragtime by
Jeff Baitis (AG7EW), upstream macOS port by Tim Vetter, macOS edition
maintenance by Eduardo (N4EAC). The bundled **voice codec**, not a modem,
is sotto v3.8 at `da438c7`, with v3.10 encoder improvements. It uses the
MIT sinusoidal core and BSD-3-Clause kissFFT. The app carries the library
and notices and loads it at runtime; Codec2 is no longer required.

See [CHANGELOG.md](CHANGELOG.md) for this edition's changes.

[macOS 0.6.0 integration and validation](docs/MACOS-060-INTEGRATION.md)
