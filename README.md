<p align="center">
  <img src="docs/media/alis-cnr-lockup.png" alt="ALiS — Archaeological LiDAR Studio, with the CNR–ISPC institutional mark below." width="600">
</p>

<p align="center">
  <strong>Archaeological point-cloud analysis for Windows and macOS, powered by CloudCompare.</strong><br>
  Prepare data. Explore geometry. Annotate, classify and validate.
</p>

<p align="center">
  <img alt="Development status: research alpha" src="https://img.shields.io/badge/status-research_alpha-d9a441?style=flat-square">
  <img alt="Target: CloudCompare 2.13.2" src="https://img.shields.io/badge/CloudCompare-2.13.2-193b56?style=flat-square">
  <img alt="Platform: Windows x64" src="https://img.shields.io/badge/platform-Windows_x64-193b56?style=flat-square">
  <img alt="Platform: macOS 27+ Apple Silicon" src="https://img.shields.io/badge/platform-macOS_27%2B_Apple_Silicon-168b80?style=flat-square">
  <a href="LICENSE"><img alt="Software licence: GPL 2.0 or later" src="https://img.shields.io/badge/code-GPL--2.0--or--later-168b80?style=flat-square"></a>
  <a href="https://doi.org/10.5281/zenodo.22934837"><img alt="Author-provided Zenodo DOI: 10.5281/zenodo.22934837; public record pending verification" src="https://img.shields.io/badge/Zenodo-10.5281%2Fzenodo.22934837-193b56?style=flat-square"></a>
</p>

<p align="center">
  <a href="https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.27/ALiS-0.1.0-alpha.5.27-Windows-x64-Complete-Setup-r1.exe"><strong>Windows 5.27 — EXPERIMENTAL</strong></a> ·
  <a href="https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-Windows-x64-Update-Setup-r3.exe"><strong>Windows 5.21 — corrected updater</strong></a> ·
  <a href="https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-macOS-arm64-Setup.pkg"><strong>Download macOS installer</strong></a> ·
  <a href="docs/USER_GUIDE_IT.md"><strong>Complete user guide / Guida completa</strong></a> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="#capabilities">Capabilities</a> ·
  <a href="#workflow">Workflow</a> ·
  <a href="#ai-assisted-development-and-transparency">AI transparency</a> ·
  <a href="https://github.com/Nicodemox87/ALiS/releases">Releases</a> ·
  <a href="https://doi.org/10.5281/zenodo.22934837">Zenodo DOI</a> ·
  <a href="https://github.com/Nicodemox87/ALiS/issues">Report an issue</a>
</p>

---

## AI-assisted development and transparency

**Developed by Dr Nicodemo Abate (CNR-ISPC) with generative AI assistance from OpenAI ChatGPT and Codex.** AI tools supported source-code development, debugging, tests, documentation and visual assets. Scientific direction, requirements and release decisions remain with the human project lead; AI is not listed as an author or a certifying authority.

**Regulatory references:** [Regulation (EU) 2024/1689 (AI Act), Article 50](https://eur-lex.europa.eu/eli/reg/2024/1689/oj), concerning transparency for specified AI systems and synthetic content, and [Italian Law 23 September 2025, no. 132, Article 25](https://www.gazzettaufficiale.it/eli/id/2025/09/25/25G00143/sg), concerning human intellectual work created with AI assistance.

**Why this notice:** this is a voluntary development-provenance disclosure, not a statement that these laws require a blanket “AI-generated” label on all AI-assisted software. The [European Commission's Article 50 guidance](https://digital-strategy.ec.europa.eu/en/faqs/transparency-obligations-under-article-50-ai-act) distinguishes source code from synthetic content subject to marking. This notice does not certify legal conformity, change licences or replace expert validation of scientific results. [Full disclosure and legal context](docs/AI_DISCLOSURE.md).

## New Windows preview — 11 December 2026

**[ALiS alpha.5.27 — EXPERIMENTAL](https://github.com/Nicodemox87/ALiS/releases/tag/v0.1.0-alpha.5.27)** · [Complete online installer](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.27/ALiS-0.1.0-alpha.5.27-Windows-x64-Complete-Setup-r1.exe) · [Offline updater for an existing configured host](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.27/ALiS-0.1.0-alpha.5.27-Windows-x64-Experimental-Setup-r3.exe).

Adds bounded background processing, block/resource monitoring, recoverable disk attributes and paged inspection. This is an opt-in research preview, **not production certification**. Back up your BIN first; CloudCompare 2.13.2 x64 / Qt5.15.2 only. The complete wizard installs/checks missing prerequisites; the offline updater does not install host/Python/drivers. Both use the same verified 5.27 plugin. Review the release's tests, checksums and limits.

Windows alpha.5.9–5.26 users with automatic update checks enabled can see the new version on the next successful daily startup check, or **Settings → Updates → Check GitHub now**. No silent download/install, telemetry or guaranteed notification to offline/opted-out users. [Update behaviour](docs/UPDATES.md).

**Keeping the 5.21 plugin?** Its corrected **revision-3 Windows installer** is now available from the 5.21 release; it fixes false rejection of the verified official host when the changelog is missing or has a longer preamble. The 5.21 native plugin is unchanged. **macOS remains at 5.21** with its existing installer and sources; no 5.27 Mac build or Qt6 support is claimed.

## Why ALiS?

> **Public baseline Windows and current macOS: 0.1.0-alpha.5.21 — CloudCompare 2.13.2 x64 / Qt5.** [Download and release notes](https://github.com/Nicodemox87/ALiS/releases/tag/v0.1.0-alpha.5.21) · **[Detailed user guide (Italian)](docs/USER_GUIDE_IT.md)** · [All changes and limits](docs/RELEASE_ALPHA521.md).
>
> New: per-view 10–100% point display in Annotation Studio; persistent/recoverable block features; scalar-field management; class/value display filters and guarded processing scope; Ground-preserving requested classes with roof/wall/pole/wire proposals; Building cleaning; DFM with overlap-conflict map and local mean, IDW, TIN or Kriging void filling. Automatic semantic proposals remain experimental and require review.
>
> **macOS alpha.5.21 is available.** The complete Apple Silicon package includes CloudCompare, Python and all six CPU classifiers, with light appearance and the new 5.21 capabilities. The Windows 5.21 ZIP updates an existing compatible CloudCompare host; it is not the older complete online installer and does not install Python or GPU drivers. This repository documents the CloudCompare plugin, not the standalone prototype.

**New to ALiS? Choose your platform:** [Windows complete installation guide](docs/WINDOWS_COMPLETE_INSTALLER.md) · [macOS installation guide](docs/MAC_INSTALLER.md). Each platform has its own installer and requirements.

Archaeological LiDAR interpretation is not just a classification problem. It requires checking the data, separating terrain from vegetation and structures, choosing meaningful spatial scales, and reviewing uncertain results.

**ALiS brings these steps into a connected CloudCompare workflow**, combining geometric analysis, expert annotation and reusable classification models. Its purpose is to support interpretation and reproducible analysis—not to replace archaeological judgement.


>

>
> **Research alpha:** outputs require operator review. Performance on one survey does not establish accuracy on a different site, sensor or acquisition configuration.

<p align="center">
  <img src="docs/media/point-cloud-preview.png" alt="Oblique view of a manually labelled LiDAR point cloud at Piazza Armerina, with ground in brown, vegetation in green and buildings in red." width="800">
</p>

<p align="center"><sub><strong>Piazza Armerina, Sicily.</strong> Display-sampled view of the manually labelled reference cloud: ground (brown), vegetation (green), buildings (red). This is a dataset illustration, not an automatic-classification result or an application screenshot.</sub></p>

## Capabilities

<p align="center">
  <img src="docs/media/alis-icons.png" alt="Coordinated ALiS icons: main tool, Session, Preparation, Terrain, Features, Annotation Studio, Classification, History and Settings." width="800">
</p>

| Workspace | What you can do |
| :--- | :--- |
| **Session & display** | Inspect cloud statistics and available metadata; display RGB or scalar fields; adjust palettes and ranges. Cached statistics avoid unnecessary recalculation. |
| **Preparation** | Access CloudCompare outlier, noise and subsampling tools; retain control over the data used downstream. |
| **Terrain** | Apply cloth simulation filtering (CSF) or progressive morphological filtering; review ground labels; derive a DTM and height above ground where supported. |
| **Multiscale features** | Compute geometric descriptors and neighbourhood statistics at selected scales; inspect the resulting scalar fields. |
| **Annotation Studio** | Work with simultaneous views and movable metric sections; select points with rectangle, polygon, lasso and similarity tools; assign and review labels. |
| **Classification** | Train, compare and reuse supervised models; cluster existing RGB/scalar-field inputs; explore vegetation–structure separation with manual review. |
| **Validation & reuse** | Inspect metrics, confusion matrices and confidence; export reports; retain models and their metadata in a local catalogue. |

## Workflow

<p align="center">
  <img src="docs/media/workflow.svg" alt="Import and inspect, prepare, derive terrain and features, choose manual annotation, supervised classification or clustering, then validate and export. Review can lead back to labels and settings." width="100%">
</p>

**Choose only the steps your task needs.** Existing scalar fields can be used for clustering without recomputing features. Manual review is part of the process: a vegetation–structure proposal is not a verified archaeological interpretation.

## Classification, with the differences made explicit

| Approach | Available methods in this alpha | Intended use |
| :--- | :--- | :--- |
| **Supervised machine learning** | Random Forest, Extra Trees, Histogram Gradient Boosting, XGBoost | Learn from labelled examples, assess held-out performance and reuse compatible saved models. |
| **Neural classification** | Descriptor-based MLP; experimental PointNet-style local XYZ network | Compare learned nonlinear or local spatial representations with descriptor-based models. |
| **Unsupervised clustering** | MiniBatch K-Means, BIRCH, Gaussian Mixture | Explore groups in selected inputs. Cluster IDs are not automatically semantic or ASPRS classes. |
| **Vegetation / structures** | Adaptive geometric proposals and feature-range review | Assist separation after ground extraction, retaining uncertain points for validation. Remaining points are not automatically buildings. |

<details>
<summary><strong>Deep learning and GPU: what is—and is not—included</strong></summary>

The PointNet-style classifier operates on local XYZ neighbourhoods. It is **not canonical PointNet with T-Nets, PointNet++, or a bundled pretrained foundation model**. No external pretrained weights are supplied.

**On macOS, this preview runs the classifiers on CPU; CUDA is unavailable and Metal/MPS acceleration is not enabled.** On Windows, supervised CUDA paths are available for XGBoost, MLP and the local PointNet-style model when their dependencies, driver and GPU are compatible. Other operations remain CPU-based; PointNet neighbourhood lookup also uses the CPU. GPU acceleration is not a blanket guarantee of faster processing.

</details>

<details>
<summary><strong>Validation and responsible interpretation</strong></summary>

- Keep training and test data separate; favour spatially separated evaluation or an independent labelled cloud over testing on training points.
- Inspect per-class metrics and confusion matrices, not only overall accuracy.
- Model confidence is not necessarily a calibrated probability of correctness.
- Density, sampling geometry, occlusion, return metadata and feature scales affect model transfer.
- Review ground labels before terrain modelling, particularly below vegetation and near structures.
- Generalisation to independent archaeological sites remains an evaluation objective, not an established guarantee.
- Load only trusted model files: some serialisation formats can execute code.

</details>

## Getting started

### Windows alpha.5.21 — current plugin and full guide

1. **[Download the Windows installer (.exe)](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-Windows-x64-Update-Setup-r3.exe)** and [verify its SHA256](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-Windows-Update-r3-SHA256SUMS.txt).
2. Save your BIN and close CloudCompare. Double-click the EXE, check the detected **CloudCompare 2.13.2 stable x64 / Qt5** folder, choose **Verifica**, then **Installa / Aggiorna**. Approve Windows if required. It replaces the old ALiS components with verified backups and automatic rollback on error: **no uninstall needed**. It preserves survey files, models and the existing Python environment. This updater does not install CloudCompare or Python.
3. Reopen CloudCompare, select the cloud and follow the **[complete operational guide](docs/USER_GUIDE_IT.md)**: Ground → DTM/HAG → features/recovery → annotation/classification → Building cleaning → DFM → save/export.

The guide explains all workspace sections, exact display percentage semantics, why Disk-only fields are not automatically visible in the cloud, resume/recovery, class codes, algorithm controls and common error messages. **[Release details and limitations](docs/RELEASE_ALPHA521.md)**.

### Choose your download

| | Windows | macOS |
| :--- | :--- | :--- |
| **Current installer** | **[Windows installer / updater 5.21 (.exe)](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-Windows-x64-Update-Setup-r3.exe)** | **[Mac 5.21 (.pkg)](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-macOS-arm64-Setup.pkg)** |
| **Host/runtime** | Existing CloudCompare **2.13.2 stable x64 / Qt5** required; Python runtime preserved, not installed | CloudCompare, Python and six CPU classifiers included |
| **Computer** | Windows x64, .NET Framework 4.x | Apple Silicon, macOS 27+ |
| **Instructions** | [Update guide, checks and limitations](packaging/windows-update/README.md) | [Mac guide](docs/MAC_INSTALLER.md) |

Both are unsigned research previews. Do not disable operating-system protections. The Windows EXE is a plugin installer/updater, not the old complete online bootstrapper. **Older Windows installers are retained only in [historical releases](https://github.com/Nicodemox87/ALiS/releases); do not use them to obtain the current plugin.**

### New: prepare a cloud for an existing model

Open **Classification → Supervised workflow → 7. Classify a cloud → Prepare data for this model**. Choose a cloud already loaded in CloudCompare **or a LAS/LAZ file on disk**, select a trusted saved model and a job folder. ALiS reads the required fields and scales, prepares bounded spatial blocks with neighbourhood overlap, and classifies them without retraining. Completed blocks can be resumed. Review the output report before applying labels.

This workflow requires Python: it is included in the Mac installer; the Windows updater preserves the existing runtime; configure Python dependencies separately for a fresh Windows installation. It preserves every source point; it does not silently downsample or change model radii. Memory limits are estimates, not an OS-enforced quota. Terrain/HAG needs explicit compatible settings. [Instructions, validation and limitations →](docs/MODEL_PREPARATION.md)

### Windows installation and troubleshooting

The new wizard detects standard installations and allows a custom folder. It validates the embedded package and 70 payload files, backs up managed files before replacement, verifies the result and attempts rollback on failure. Logs persist under `%LOCALAPPDATA%/ALiS/InstallerLogs`; verified backups are under `CloudCompare/ALiS-Backups`. A Qt6/wrong-version host or running CloudCompare is refused explicitly rather than modified.

**[Installer/update guide and test scope](packaging/windows-update/README.md)** · [Manual ZIP alternative](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-CloudCompare-2.13.2-Windows-x64.zip) · [Updater source](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-Windows-Update-Source-r2.zip) · [Build plugin from source](BUILDING.md)

Nine tests passed against the real EXE in isolated fixtures, including old-plugin upgrade, safe reinstall, data preservation, locked-file rollback and corrupt-payload refusal. GUI preflight and native DLL loading also passed. These are not clean-machine, interactive UAC or all-Windows-version certification. The native plugin is unchanged from 5.21. **The EXE is unsigned**; SmartScreen or managed-device policies can still require review. Keep the log and backup if an update fails.

Native terrain/features/annotation do not need Python. ML/DL and block orchestration require the configured Python dependencies; the new updater leaves that runtime unchanged. Fresh installations need a compatible CloudCompare host first. No GPU drivers are installed and the updater does not change registry uninstall entries.

### macOS: download and install

**[Download macOS installer (.pkg)](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-macOS-arm64-Setup.pkg)** · [Mac source ZIP](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-0.1.0-alpha.5.21-macOS-Source.zip) · [Mac SHA-256 checksums](https://github.com/Nicodemox87/ALiS/releases/download/v0.1.0-alpha.5.21/ALiS-macOS-SHA256SUMS.txt) · [Mac validation](docs/MAC_PORT_ALPHA521.md)

1. Check **Apple Silicon** and **macOS 27 or later** in About This Mac. Intel Macs and macOS 15/26 are not supported by this package.
2. Download the `.pkg`, save your work and quit ALiS, then open the installer. Authorize installation when macOS asks.
3. This preview has **no Apple Developer ID signature or notarization**. If macOS blocks it, attempt to open it, then go to **System Settings → Privacy & Security → Open Anyway** and confirm. The app may need the same authorization on first launch. Managed Macs may require IT approval; do not disable Gatekeeper.
4. Open **Applications → ALiS**. CloudCompare, the plugin, Python, LAS/LAZ support, scikit-learn, XGBoost and PyTorch are included. No separate installation or first-run dependency download is required.
5. Load a small **copy** of a cloud, select it, inspect coordinate units and available fields, and start with a bounded test. No trained models or private survey data are bundled. Do not infer an EPSG when the source lacks a CRS.

**Updates:** ALiS checks the official GitHub releases in the background at most once per day. Use **Plugins → ALiS → ALiS Settings → Updates** to check manually or disable automatic checking. Only compatible Mac packages are offered. Confirm the download, save your work, quit ALiS, then open the verified package shown in Finder. Future Mac versions need a matching installer and update manifest; publishing a Windows-only release does not update the Mac app.

**Data preservation:** the installer manages `/Applications/ALiS.app` and backs up the previous bundle under `/Library/Application Support/ALiS/Backups`. It preserves external data, models, reports, preferences, other CloudCompare installations and shared dependencies. Keep personal files outside the app bundle; plugins added inside an old bundle are retained in its backup and need a compatibility check before reuse. To uninstall, quit ALiS and move ALiS.app to the Trash; your external data and backups remain.

**Validation scope:** Mac alpha.5.21 passed 11 native suites, 16 updater tests and 46 Python tests (one CUDA-only test skipped), with installer extraction/relocation checks. GUI import/display was checked on a declared 12,028-point crop; GPS round trips preserve labels and both extra fields. These are functional checks, not scientific accuracy or full-survey benchmarks. [Mac validation](docs/MAC_PORT_ALPHA521.md) · [Full Mac guide](docs/MAC_INSTALLER.md)

Source code lives in [plugin](plugin); presets in [profiles](profiles). See [third-party notices](THIRD_PARTY_NOTICES.md), [contributing](CONTRIBUTING.md) and [security guidance](SECURITY.md). Existing Windows release assets are retained unchanged. Mac installers and their corresponding source/checksum assets are additional downloads; future binary revisions receive a new version or Mac build number.

## Roadmap

**Completed — macOS alpha.5.21.** Native Apple Silicon build, regression tests and a complete installer with GitHub update checks are available alongside the Windows download.

Further Mac work covers older macOS releases, Intel builds if feasible, wider hardware validation, and future Developer ID signing/notarization.

Work in progress—not a list of shipped capabilities:

- Extend Mac compatibility beyond the current Apple Silicon / macOS 27+ preview.
- Broader validation across archaeological sites and acquisition conditions.
- Improved tutorials, worked examples and documented reproducibility checks.
- Validated adapters for external pretrained models.
- Community-contributed datasets and model sharing with provenance, compatible labels and quality review.
- Simplify Windows runtime setup further; expand validation of the self-contained Mac package.
- Implement LLM models to manage the workflow.

## Feedback & collaboration

Use [GitHub Issues](https://github.com/Nicodemox87/ALiS/issues) for bugs, ideas and feature requests. Include the ALiS version, CloudCompare version, operating system, processing steps and relevant logs. Remove personal paths and sensitive information before sharing files.

**Contact:** [nicodemo.abate@cnr.it](mailto:nicodemo.abate@cnr.it)

## Author & affiliation

**Created by Dr Nicodemo Abate**  
Tecnologo — CNR-ISPC, Sede Secondaria di Milano  
Consiglio Nazionale delle Ricerche — Istituto di Scienze del Patrimonio Culturale

<img src="docs/media/cnr-ispc.png" alt="CNR-ISPC institutional logo" width="240">

The affiliation identifies the author's institution; it does not imply institutional certification of the software or its outputs.

### Development responsibility

ALiS was developed with assistance from generative AI tools (**OpenAI ChatGPT/Codex**) for source code, debugging, tests, documentation and visual assets. Scientific direction, requirements and release decisions remain with **Dr Nicodemo Abate, CNR-ISPC**. AI is not an author or a certifying authority. Automated tests do not replace expert review of scientific results.

This is a development-provenance disclosure, distinct from the ML/DL classifiers in the tool; it is not a claim of regulatory certification or a change to software/third-party licences. [Full disclosure and official regulatory references](docs/AI_DISCLOSURE.md).

## Citation

**Zenodo DOI supplied by the author:** [10.5281/zenodo.22934837](https://doi.org/10.5281/zenodo.22934837).

When describing your workflow, identify **ALiS — Archaeological LiDAR Studio**, Nicodemo Abate, the software version used and this repository URL. Basic software attribution is provided in [CITATION.cff](CITATION.cff); use the published Zenodo record for the final deposit citation once accessible. Associated scientific publications will be linked when available.

## Licence

**Software:** GNU General Public License, version 2 or later (**GPL-2.0-or-later**). See [LICENSE](LICENSE). Third-party components retain their respective licences.

**Original documentation:** unless otherwise indicated, [Creative Commons Attribution 4.0 International (CC BY 4.0)](https://creativecommons.org/licenses/by/4.0/). Institutional logos and third-party materials are excluded and remain subject to their respective rights. See [media notes](docs/media/README.md).

Research-alpha status describes maturity; it does not add a non-commercial or research-only restriction to the software licence.
