# Ragtime Prop local macOS integration — 2026-12-11

Source: https://github.com/pdxlocations/ragtime-plugins
Revision: `d809147cba00ba4f859cb54c36b860765e159e25`.
Plugin: Ragtime Prop 0.1.13, MIT; experimental/local App ID 0xF102.
Renderer: resvg-py 0.5.0, CPython 3.10 ABI3, macOS arm64 wheel, with all upstream
renderer/dependency notices retained. The renderer runs under our private
Python 3.13.18. A small launcher supplies the plugin directory under Python's
isolated mode. Native plugin extensions are verified and signed before the app.

Prepare the upstream source using its scripts/setup_plugin.py with the private
Python; then run packaging/macos/add-ragtime-prop.py with --source, --base and
--out for each edition. Configure RAGTIME_ARCADE_PAYLOAD to that new directory.
The existing resource-plugin discovery and saved On/Off choices are unchanged.
No modem or radio-control changes are needed. Radio Arcade and pixelQSO remain.

The Propagation tab downloads KC2G MUF and foF2/NVIS charts, retaining attribution.
Internet is required for current charts and path predictions. This plugin does
not transmit, tune the radio or send charts over RF. External charts/model data
are retrieved at runtime, not redistributed. Station overlays use only locations
the plugin actually receives or that the user selects/enters; they are not the
entire Ragtime heard list. Follow the upstream README for interpretation.

Tests cover map projection, station overlays, profile/path predictions, native
UI, no transmission, and the real packaged apps with external Python excluded.
Use the private runtime for network rendering checks; keep TLS verification on.
