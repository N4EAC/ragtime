# macOS 0.6.0 integration

Ragtime: exact upstream v0.6.0-beta, a26e635b8b239f191e1cbc664a5a5aec9a7cbfa2.
Bundled Data2G: exact v1.0.0-beta3 HF, 5bd22dd0fb6b63e252f822f604f48cdb98e7f70c.
Sotto: d98494bb40419733713310a3b10dede9635fd420; newer upstream changes inspected
at 7492e4f affect fixed-point/slim code, not the desktop library shipped here.
Ragtime remains MIT licensed. Keep all component notices in the applications.

Built-in Core Audio devices temporarily assigned to a modem no longer remain
excluded from voice forever. Active modem devices and remembered external radio
cards remain protected. Recovery accepts both editions' saved device names.
The regression checks recovery and continued exclusion while actively in use.

The modem monitor controls live preview only while visible and reports waiting
for radio audio, stopped engines and audio trouble. Data2G already enabled live
preview by default; an empty monitor alone does not establish a decoder fault.
TCI needs an active audio server at the configured address. Detected/decoded
burst data and live constellation are checked using generated beta3 CPM/OFDM
signals, without RF. Beta1/beta2 stations remain incompatible with beta3.

Preserve the editable frequency field, upstream list parser and bandwidth flags,
manual Enter tuning, preset comments, graphic text-editor action, Clear/log
features, independent profiles and three packaged plugins in both editions.
The 0.6.0 additions include QSY/QRT, tuner controls, languages, phone/desktop,
control socket and broadcast-format handling. About remains plain, under Help,
with component revisions and UTC build date.

Validation includes both native suites, actual microphone enumeration from
stale saved exclusions, CAT/About/manual-entry checks, plugin UI tests, external
Data2G GUI connection and bundled HAND expiry. No microphone recording or
hardware RF/ALC test is performed by this integration check.

Results: bundled 85 tests passed after the roll-call correction; standalone 82
passed. Each suite skipped one optional spell-backend test. Real packaged apps
passed live CPM/OFDM, CAT/About, HAND expiry, three-plugin UI and external
Data2G GUI/command/KISS/session-socket checks. Both real audio backends listed
this Mac's built-in microphone with stale exclusions deliberately supplied.
