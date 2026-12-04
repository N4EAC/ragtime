# Radio Arcade in the macOS releases

Radio Arcade 0.3.3, revision `6f7b89e2e856402f3efc6af491be13aed35e063a`,
is shipped under Contents/Resources/Plugins/radio-arcade. Its manifest runs
our private, relocatable CPython 3.13.18 runtime under Resources/PluginRuntime.
Python and every dependency's original licenses are included. The runtime
and license archives are SHA-256 pinned in build-radio-arcade.py.

The plugin is enabled on a fresh profile. Settings > Plugins may turn it off,
and that choice persists. It is read-only; disable rather than uninstall the
packaged copy. Development and user-installed plugins take precedence.
Per-edition game data remains in the existing plugin-data folder. Standard
native game tabs need no Qt/PySide installation. Experimental Hand discovery
has two known failures in the upstream tests; ordinary native-tab, game and
packaging tests pass. No automatic Hand replies are enabled by default.

Prepare and include the resources (Apple Silicon):

    python3 packaging/macos/build-radio-arcade.py --work build-macos/arcade
    cmake -S . -B build-macos -DRAGTIME_ARCADE_PAYLOAD="$PWD/build-macos/arcade/payload"
    cmake --build build-macos --parallel

Deploy a fresh staging app with packaging/macos/deploy.sh. That recipe signs
and checks the private runtime before signing the app. Run the packaged GUI
check with external Python removed from PATH:

    python3 packaging/macos/check-radio-arcade-ui.py --build build-macos --app path/to/staged.app

The check launches only temporary profiles with modem connections disabled
and plugin transmissions blocked. It verifies a real child-process handshake,
native tab creation, preserved chat navigation, persistent Off and installed
plugin precedence.

The full suite keeps Ragtime upstream `ef6cd5f`, updates Data2G to
`65ef62d0a867e941dd29dc617685343c8bb61ace` (1.0.0-beta1), and Sotto to
`d98494bb40419733713310a3b10dede9635fd420`. Sotto's speech source is unchanged
from `da438c7`; only watermark tools changed. Data2G's native suite and silent
TCI loopback test the new TX path; on-air hardware tests remain for the user.

Compatibility correction: the prior engine at `770c594` reported 0.6.0 but
was a development snapshot using protocol 16. Official 0.6.0 and 0.6.1 use
protocol 15. The included 1.0.0-beta1 uses protocol 16; do not infer RF
compatibility from the old version label alone.
