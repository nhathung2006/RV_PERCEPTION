# Scoped review of live-network corrections

All 14 source hashes in `review-fixes.md` matched the reviewed files. The five original findings are resolved for the input and transport paths that raised them. One shutdown regression remains when a JSON consumer keeps a pipe open and stops reading.

| Prior finding | Verdict and evidence |
|---|---|
| Fatal model error after a successful frame | Resolved. The client validates the error envelope and preserves the diagnostic in `ModelFailure`. The worker bypasses reconnect and records a fatal error. The two-frame loopback regression covers a valid result followed by `model_failure`. |
| Shutdown during capture wait or connect | Resolved for both waits. The worker treats intentional cancellation as a normal exit. A numeric IPv4 connection uses nonblocking readiness polling and checks stop at least every 100 ms while waiting. Shutdown joins the network worker before reading its final state. Tests cover an idle capture slot and a pending connection. |
| Missing lost IDs and obscured top-edge markers | Resolved. The status area extends below the matched image. Lost IDs appear there without a marker, and a marker at row 19 survives drawing. The regression verifies that pixel and the lost ID label's position. |
| Missing request RTT | Resolved. The sender measures after RGB conversion, immediately before sending, through receipt and JSON decoding of the reply. A second measurement starts at PC read completion. The old-sample loopback regression distinguishes the two measurements by over 600 ms. Both use the PC clock. |
| Accepted pacing slower than the receiver idle deadline | Resolved. The CLI accepts 1–60 FPS, and the worker uses the lower of its requested rate and the negotiated limit. The 1 FPS minimum leaves four seconds of idle-deadline margin at steady state. |
| Receiver's configured ceiling | Resolved. The app constructs one cadence controller outside its accept loop, advertises its effective limit, and waits before every inference. The limit is the lower of the configured rate and 9 FPS. The session suite checks spacing and interrupting a long wait. |
| Six flattened RKNN outputs | The acceptance branch matches the kit-reported INT8, undefined-format, rank-three shapes at 1,600, 400 and 100 cells, each with class and 64-channel regression heads. The existing decoder validates dimensions, physical strides, storage and quantization. The simulated ABI test exercises successful decode and restoration of a 640×480 input, rejects blocked and reversed-axis fixtures and checks cleanup. Actual NPU output and live performance require the separate kit run. |

## New shutdown finding

**A stalled JSON consumer can prevent shutdown and report creation.** In `tools/camera_sender.py:94` the network worker writes and flushes JSON synchronously. If an open downstream pipe stops draining, the worker can remain inside that write after a duration limit or window close. The new unconditional join at line 158 then prevents window destruction and report creation. This affects preview with `--json` and headless runs with piped output.

In a focused Windows check, the production worker processed a controlled valid result and wrote to an already full local pipe. It remained alive after the stop event and exited immediately after the reader freed space. Keep normal JSON output lossless, bound pending output, and arrange for application shutdown to interrupt outstanding output before joining. A focused regression can stop a run with an open undrained output sink and check that the process finishes and writes the report.

The 16-test Python result and targeted C++ results are recorded in `review-fixes.md`. This review inspected the regression assertions and ran the separate pipe-backpressure check. A full host rerun and physical kit verification were in progress under the integration owner.
