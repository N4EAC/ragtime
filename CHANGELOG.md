# Changelog

## 0.5.0 — local build, 2026-12-03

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
