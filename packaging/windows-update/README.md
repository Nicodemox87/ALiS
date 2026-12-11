# ALiS Windows installer / updater, alpha.5.21 revision 3

This offline EXE installs or replaces ALiS inside an **existing CloudCompare 2.13.2 stable x64 / Qt5 installation**. It is not a complete CloudCompare/Python bootstrapper. It uses the unchanged, SHA256-pinned alpha.5.21 Windows payload. No survey data or models are bundled.

## Install or update

1. Download `ALiS-0.1.0-alpha.5.21-Windows-x64-Update-Setup-r3.exe` and its SHA256 checksums from the official release.
2. Save your project and close every CloudCompare window.
3. Double-click the EXE. Check the detected CloudCompare folder, or select the actual folder containing `CloudCompare.exe` and `Qt5Core.dll`.
4. Choose **Verifica**, then **Installa / aggiorna**. Windows requests administrator approval only when needed for a protected destination such as Program Files.
5. Wait for **Aggiornamento completato**. Reopen CloudCompare, open ALiS and reload your saved BIN project. No old ALiS uninstall is required.

The wizard checks the embedded ZIP, every payload file and host architecture/version before replacement. Existing managed files are backed up and verified first under `CloudCompare/ALiS-Backups`. Replacements are verified; errors trigger reverse rollback. An incomplete rollback is explicitly reported. Backups remain available for inspection. It preserves external LAS/LAZ/BIN files, models, preferences, Python environments and other plugins; existing ALiS program files are replaced deliberately.

Logs are retained under `%LOCALAPPDATA%/ALiS/InstallerLogs` and can be opened from the wizard. The JSON beside each log records success/failure, the backup folder and rollback status. If installation fails, retain the log and backup; do not delete or overwrite them while investigating.

## Requirements and limits

- Windows x64 with .NET Framework 4.x (the updater uses the Windows Forms Framework runtime).
- CloudCompare **2.13.2 stable / Qt 5.15.2**, not 2.14/Qt6, x86 or ARM64. Revision 3 recognizes the tested official host by SHA256 even when `CHANGELOG.md` is absent, or accepts an explicit compatible executable ProductVersion. A changelog alone cannot establish compatibility. It reads the first release heading within 256 lines, including Markdown headings, and rejects conflicting/newer/prerelease declarations instead of searching historical entries for an old version. Qt architecture/version is also checked.
- The existing Python runtime/dependencies remain unchanged. Native terrain/features/annotation do not require Python; ML/DL still require their configured runtime.
- The EXE is **unsigned**. Verify source and checksum; do not disable Windows security protections. SmartScreen behaviour and managed-machine policies have not been certified.
- No registry uninstall entries, host software, Python runtime or GPU drivers are installed by this updater. Existing uninstall entries are not revised.
- Tests cover isolated local fixtures using real host binaries and a real older ALiS DLL. They do not constitute a clean-machine test, an interactive UAC test or testing of every Windows version.

## Validation: 23 November 2026

Nine tests passed against the compiled production EXE: update from an older plugin with data preservation; safe reinstall; Qt6/wrong-version refusal; x86 refusal; missing-host diagnostics; downgrade refusal; locked-DLL rollback after prior changes; embedded-payload self-test; tampered-payload refusal. Test fixtures and build outputs were stored on F:, not in a production CloudCompare installation.

## Revision 3 compatibility correction: 9 December 2026

The old first-nine-lines changelog requirement could refuse compatible hosts.
Thirteen real-EXE fixture tests pass, including the original nine scenarios,
missing changelog for the pinned official host, a release heading after a long
preamble, a newer heading followed by old history, and refusal of an unidentified
binary even with a compatible-looking changelog. Missing metadata is reported as
unverifiable, not falsely diagnosed as Qt6. Logs record executable and Qt hashes
and detected version metadata. No compatibility guard is bypassed.

The updater now checks whether the selected host executable is running; an open
CloudCompare from a different installation is not closed or modified. Native
alpha.5.21 payload, projects and Python runtimes are unchanged. These fixture tests
do not establish the version or installation outcome on a remotely reported PC;
its About information and log are still needed to confirm that case.

## Rebuild and test

Use Python 3.11+ and the installed Windows .NET Framework x64 C# compiler. Run `python tools/build_windows_update.py --payload <official-5.21-Windows-ZIP> --out <output-folder>`. The builder refuses a different payload hash and includes updater source, tests, icon and licence in its source archive.

Set `ALIS_UPDATE_EXE`, `ALIS_UPDATE_WORK`, `ALIS_UPDATE_PAYLOAD` and `ALIS_OLD_ZIP` to explicit local paths, then run `python -m unittest tools.tests.test_windows_update -v`. The tests read the existing host binaries but modify only freshly created test fixtures. The fixtures are retained for inspection.

For managed deployments, `--silent --target <explicit-host-folder> --log <new-log-file>` never requests elevation automatically. Exit 0 means verified success; 2 means failure with prior files preserved/restored; 3 means incomplete rollback; 4 means an initialization/argument error. `--self-test` checks only the embedded payload without modifying a host.

