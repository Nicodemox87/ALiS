# ALiS alpha.5.27 experimental preview

**Experimental, opt-in release for Windows x64 and macOS Apple Silicon based on CloudCompare 2.13.2 / Qt 5.**
Use the [separate Windows and macOS downloads](https://github.com/Nicodemox87/ALiS/releases/tag/v0.1.0-alpha.5.27). The Mac installer requires macOS 27+ and includes the CPU runtime. See the [Mac guide](MAC_INSTALLER.md) and [Mac validation](MAC_PORT_ALPHA527.md).

Compared with the public alpha.5.21 baseline, the development line adds bounded
background feature orchestration, localhost progress and block/resource display,
recoverable on-disk attributes and paged inspection, memory planning, CPU/device
selection infrastructure and additional failure/recovery diagnostics. Feature
identities and original point IDs remain explicit. Scientific class proposals,
Building cleaning and interpolation require expert review.

Save and retain a backup of your BIN before installing. The Windows offline updater replaces
managed ALiS plugin/worker files inside a verified compatible host, retaining
verified backups and rolling back on errors. It does not install CloudCompare,
Python, CUDA drivers or a training model. It does not delete external surveys,
projects or models. Projects created with newer features may not be usable with
older plugins; never rely on the installer backup as your only project backup.

The same revision-3 host check as the baseline correction is included. Missing
CHANGELOG.md is not evidence of Qt6; real 2.14/Qt6 hosts remain incompatible.
The installer is unsigned: verify the official release origin and attached SHA256
list; do not disable Windows protections.

Validation records accompanying the package describe local build and synthetic
tests only. They are not a clean-PC or interactive-UAC acceptance test and do not
guarantee performance on all RAM sizes or GPUs. CUDA is optional and only used
on supported paths; CPU fallback and native operations remain available. No
private point clouds, trained models or unpublished manuscript results are bundled.

Use the separately attached corresponding-source archive for this experimental
binary. The historical 5.21 release tag and automatic source archives are not the
source of the 5.27 binary. The Windows package manifest records source and payload hashes. The Mac release includes its own corresponding sources and SHA-256 manifest.

