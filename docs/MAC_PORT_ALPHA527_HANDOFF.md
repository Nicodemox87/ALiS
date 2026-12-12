# ALiS macOS alpha.5.27 — native handoff, 11 December 2026

Status: PREPARATION ONLY. No macOS 5.27 binary has been built, installed, tested or published by this handoff. Keep the public Mac 5.21 package and Windows releases intact.

## Starting point
- Repository: Nicodemox87/ALiS.
- Port branch: port/macos-alpha5.27.
- Parent experimental Windows source snapshot: 5a2ae27aa1154615263b31c2903691cde05eae20.
- Windows release: v0.1.0-alpha.5.27; native plugin/worker are NOT Mac binaries.
- The common 5.27 source already contains background feature orchestration, localhost block/resource monitoring, recoverable disk attributes, paged inspection, memory planning, CPU/device dispatch and failure diagnostics.
- The previous Mac 5.21 baseline details and known host fixes are in docs/MAC_PORT_ALPHA521.md. Use remote/main Mac tooling as reference rather than the stale Windows working-copy metadata.

## First actions on the user's Mac
1. Inspect the selected local repository, git status, branches and remotes. Preserve uncommitted changes and existing app/data. Fetch the port branch safely; use a separate worktree if needed. Do not reset or overwrite a dirty checkout.
2. Inventory macOS version, Apple architecture, RAM/free disk, Xcode tools, CMake/Ninja, Qt5, Eigen/CGAL/LASzip/OpenMP and Python. Preserve the existing working 5.21 installation.
3. Read repository AGENTS.md, BUILDING.md, docs/MAC_PORT_ALPHA521.md, tools/build_macos.sh and installer/audit scripts. Do not follow historical handoff statements claiming there is no Mac build at all: Mac 5.21 is already published.
4. Save progress and evidence in a dedicated local build/output directory, not in synced Desktop folders. Use only a small authorized LAS/LAZ fixture.

## New reported bug: missing visibility checkboxes in CloudCompare's left DB Tree
The user reports that opening clouds on Mac does not show the checkboxes used to show/hide each cloud. This has NOT yet been reproduced and the cause is unknown.
- Capture the actual app/version, tree and loaded objects before modifying anything.
- Distinguish a hidden/narrow DB Tree, collapsed groups or disabled objects from invisible drawn check indicators.
- Inspect Qt CheckStateRole, ItemIsUserCheckable/item flags, delegate/style check-indicator geometry and any global palette/stylesheet. Do not assume it is just dark mode.
- Compare default Mac style and the app's light theme; check Retina scaling, selected/unselected rows and different object types.
- Preserve user settings; no global settings deletion or blanket reset.
- Fix at the appropriate host/plugin layer, with a regression. If a host patch is required, retain the pinned CloudCompare 2.13.2 baseline and publish its corresponding patch/source.
- Interactive acceptance: at least two clouds, all checkboxes visible, checked/unchecked states clearly distinct, mouse and keyboard toggles truly show/hide the correct cloud, no label/geometry mutation; verify fresh app launch and BIN reopen. Save before/after screenshots.

## Port and packaging checks
- Preserve Mac 5.21 GPS no-data import fix, light appearance and CGAL Delaunay backend.
- Verify recovery/UI tests use the appropriate Mac Qt platform; a Windows-oriented test launch must not cause a false port failure. Do not remove failing tests.
- Bundle ALiS_prepare_block as arm64 plus every required new worker module and monitor HTML/CSS/JS asset. Check execution after app relocation and paths containing spaces.
- Background flow: explicit project save -> confirmed CloudCompare exit -> bounded worker -> honest monitor progress/errors -> functional stop/resume -> guarded reopen. No duplicate job, no false 'active' monitor, no automatic full-array import beyond available memory.
- Verify Mach RAM reporting and reserve under realistic memory pressure. ProcessMemoryLimit currently reports unsupported outside Windows: Windows Job Object quotas do not establish a hard macOS quota. Do not claim RLIMIT_RSS is an effective substitute without proof.
- Use tested CPU paths on Apple Silicon. CUDA is not a Mac backend. Do not advertise Metal/MPS acceleration unless separately implemented and verified for each path.
- Update Mac release/bundle metadata consistently to 0.1.0-alpha.5.27 only for a newly compiled build. Preserve the actual deployment minimum (current public package: macOS 27+ arm64); do not silently lower it.
- Run all native suites, Python/monitor/update tests, all six CPU classifiers, actual LAS/LAZ roundtrips, feature-block edge/core/halo cases, save/reopen/resume, paged display and packaging relocation/dependency/signature audits.
- Build the PKG, extract and compare its payload, install/update side-by-side or with recoverable backup, then verify the installed app on this Mac.
- Record signing/notarization honestly. Never disable Gatekeeper or other security controls.
- Only after native/interactive/installer acceptance attach the NEW PKG, corresponding sources, SHA256 and ALiS-macOS-arm64.json to the 5.27 experimental release. Preserve the old Mac 5.21 assets and all Windows assets.
- Verify the existing Mac updater discovers the new compatible package from the live public manifest without offering Windows files.

## User-facing completion
Provide the actual working installed app and PKG locations, GitHub links, screenshots demonstrating repaired DB Tree checkboxes, test counts and known limitations. Do not report the Mac port complete based on Windows tests or this checklist.
