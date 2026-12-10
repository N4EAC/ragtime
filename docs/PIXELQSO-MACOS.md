# pixelQSO integration — 2026-12-10

Ragtime's latest published release is v0.5.0-beta (`ef6cd5f`), already included
in both editions. Newer unreleased main commits were inspected but are not
part of this release-based update. The bundled engine is updated to the latest
published Data2G release, 1.0.0-beta2 (`b1d6df4bbb2082fb5329be8c60954a6b09f34788`).
Upstream states no compatibility break from beta1. Sotto and Radio Arcade stay
at the previously validated pins; this update does not change their code.

The exact pixelQSO Ragtime 0.3.4 ZIP is SHA-256 pinned in
packaging/macos/add-pixelqso.py. Plugin commit:
`8704796b98ab15c7bd2b047561b0e029745dc278`.
Use the existing private Python runtime; native sending, receiving, previews
and Contacts archival do not require the optional standalone Qt editor.

Prepare a fresh per-edition payload from the existing Arcade/Python resources:

    python3 packaging/macos/add-pixelqso.py --base BASE_PAYLOAD --out NEW_PAYLOAD --edition bundled --zip pixelqso.zip

Use --edition standalone for Ragtime macOS. Configure CMake with
-DRAGTIME_ARCADE_PAYLOAD=NEW_PAYLOAD. Resource-plugin discovery now scans all
plugin manifests; development and user-installed copies retain precedence.
Default-on shipped plugins still honor the user's saved Off choice.

Bundled editor bridge: command 18300, KISS 18100. Standalone: command 19300,
KISS 19100. Environment overrides remain available. Receive caches live in
the per-edition RAGTIME_DATA_DIR. The normal shared PixelQSO Contacts archive
is retained, and the optional editor starts only on operator request.

The maintainer confirmed permission from the pixelQSO author to redistribute
this plugin in these app downloads on 2026-12-10. Keep the exact upstream
archive and its original notices, including the Ragtime SDK MIT license.
This permission does not change the licenses of Ragtime or its other components.

Verification uses pixelQSO's tagged integration tests and real packaged-app
checks with external Python excluded from PATH. Tests isolate data directories
and disable transmissions; no physical-radio testing is claimed.
