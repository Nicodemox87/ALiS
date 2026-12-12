# ALiS alpha.5.27 macOS experimental port

Built on an Apple M4 Max with 36 GB of RAM and macOS 27.0.1. The installer targets Apple Silicon with macOS 27 or later and includes CloudCompare 2.13.2, Qt 5, a native block worker and a bundled Python runtime. Classifiers run on CPU. The application uses an ad hoc signature and the installer is not notarized.

The macOS DB Tree fix supplies visible checked and unchecked artwork while retaining Qt's existing mouse and keyboard handling. The 5.21 comparison displayed two loaded and enabled synthetic clouds with blank checkbox areas. In the 5.27 development host, the same DB Tree showed the indicators on reopening a two-cloud BIN. A click hid the red cloud while leaving the blue cloud enabled. Selecting the red row and pressing Space restored it. Both inputs contain 400 points.

Qt 5 string conversions, the offscreen test platform and the final read from the isolated worker's output were corrected. The existing spatial block regression now verifies both worker and parent timing records on this Mac. The 14 native regression suites and 16 update tests passed. The macOS resource monitor uses available memory and reserve checks. A Windows Job Object hard process memory limit is unavailable on macOS.

The complete packaged app repeated the visibility test on the blue cloud. A GUI handoff saved the two-cloud BIN and closed CloudCompare. The detached worker produced 400 rows with identical coordinates and labels plus 28 extra attributes. The monitor reported completion, disabled Stop/Resume and reopened the saved BIN with both clouds. The relocated runtime's suite includes an HTTP stop/resume test, native block execution and all six CPU classifiers. On the first complete package, 85 Python tests passed and the CUDA-only test was skipped. Six LAS/LAZ round trips preserved coordinates, labels, GPS values and both original-index fields.

Use the separate macOS installer in the 5.27 release when available. It keeps an application backup before replacing an older installation. Save your work and quit ALiS before an update. The experimental release and its automated checks do not establish accuracy on an archaeological survey.
