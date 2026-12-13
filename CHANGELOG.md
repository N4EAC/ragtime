# Changelog

## 0.6.0 beta 1 — 2026-12-12

- Integrate upstream 0.6.0-beta (`a26e635`): per-frequency bandwidth,
  QSY/QRT, antenna tuner, languages, phone/desktop, local control socket
  and broadcast-format improvements.
- Restore built-in Mac microphones/speakers hidden by stale radio-card memories,
  while retaining active radio-device isolation and external-card memories.
- Preserve Soft TNC, editable frequency entry, TextEdit, Clear buttons, logs,
  branding, About revisions/date and Radio Arcade, pixelQSO and Ragtime Prop.
- No modem is bundled; external Data2G beta3 integration is validated separately.

## 0.5.0 beta 4 — 2026-12-11

- Add Ragtime Prop 0.1.13 (`d809147`) alongside Radio Arcade and pixelQSO.
- Include its pinned resvg-py 0.5.0 macOS renderer and original notices;
  native Propagation charts use the private Python without a system install.
- Preserve plugin Off preferences, user-plugin precedence and per-edition data.
- Keep the current Ragtime release, Data2G beta2, Sotto, UI and radio controls.

## 0.5.0 beta 3 — 2026-12-10

- Verify both editions include the latest published Ragtime release, 0.5.0-beta.
  Unreleased main-branch changes are not included in this release-based build.
- Update bundled Data2G to 1.0.0-beta2 (`b1d6df4`), including stopped-audio
  recovery, PTT/shutdown fixes and updated receive-mode reporting.
- Add pixelQSO 0.3.4 from its checksum-verified Ragtime plugin release alongside
  Radio Arcade, using the private Python runtime. Preserve plugin Off choices.
- Keep distinct loopback editor-bridge ports and receive caches for each edition.
  The optional standalone pixelQSO editor is not installed by this update.

## 0.5.0 beta 2 — 2026-12-03

- Include Radio Arcade 0.3.3 (`6f7b89e`) and private Python 3.13.18 in both apps.
  Native plugin tabs need no separately installed Python or Qt. Preserve
  each edition's game data and plugin on/off preference; installed copies
  override the read-only packaged plugin.
- Update the bundled Data2G engine and external-host validation to
  1.0.0-beta1 (`65ef62d`): streaming transmit audio, faster TX preparation,
  fixed per-mode transmit gain and the upstream clipping fixes.
- Retain protocol 16. Official Data2G 0.6.x uses protocol 15 and is incompatible;
  our prior `770c594` development snapshot already used protocol 16 despite
  its 0.6.0 version label.
- Update Sotto provenance to latest `d98494b`; only watermark tooling changed
  since the previous speech-codec pin, with the voice API and format retained.
- Preserve Ragtime 0.5.0, frequency/CAT controls, history, logs, Ear, About,
  icons and startup; standalone continues to use an external modem.

## 0.5.0 beta 1 — 2026-12-03

- Integrate Ragtime 0.5.0-beta through upstream `ef6cd5f`.
- Include optional PSKReporter spotting and live reception feed, off by default.
- Include plugin Globus layers, hover/click/menu support, and burst-yield fixes.
- Preserve macOS manual frequency entry and presets, Clear/history, logs,
  startup/branding and Help > About with build date and component revisions.
- Retain Data2G 0.6.0 HF (`770c594`) for the bundled engine and external-host
  validation, and Sotto `da438c7` for voice. These dependency pins are unchanged.

## 0.4.0 beta 3 — 2026-12-02

- Integrate Ragtime upstream `8e33a5c`: plugins, spelling, idle CPU improvements,
  updated Hand-window scheduling and plain KISS support.
- Update sotto to `da438c7`, replacing Codec2 with its MIT core and BSD kissFFT.
- Preserve manual CAT entry, frequency presets, Clear, history search, logs,
  branding, startup animation and the separate macOS app settings.
- Keep About under Help with build date and component revisions.
- Validate the external-host connection against Data2G 0.6.0; no modem is bundled.
- Include the persistent paged-history Clear fixes from the bundled edition.

## 0.4.0 macOS edition beta 2 — 2026-11-24

- Verify current Ragtime `00ac994` and sotto `e707134`; neither has new commits.
- Validate compatibility with external Data2G `95c94b1`, including its HF
  profile and command/KISS/session ports. No modem is embedded in this edition.
- Retain the native macOS UI, audio, frequency controls, Clear controls,
  session logs and independent app identity.

## 0.4.0 macOS edition — 2026-11-23

based on upstream repository
