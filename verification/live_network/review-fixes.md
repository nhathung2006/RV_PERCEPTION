# Live network review fixes

The Windows sender now distinguishes a validated `model_failure` from recoverable connection and protocol errors. A fatal reply sets the worker's stop event and diagnostic even after a successful frame. Timed or manual shutdown during a capture wait or connection attempt leaves `fatal_error` empty. TCP connect uses a numeric IPv4 target without DNS lookup, an eight-second total deadline, and readiness waits of up to 100 ms so shutdown can interrupt it. The network thread is joined before the sender writes its report.

The latency report and preview show both PC request RTT and PC read-to-result duration. The RTT clock starts immediately before the first send, after BGR to RGB conversion, and stops when the complete JSON reply is received. The second measurement starts at PC read completion. Both use `perf_counter_ns` without comparing PC and kit clocks. The preview draws the status strip below the image and lists lost track IDs there. A lost track has no image marker. The sender accepts `--fps` from 1 to 60 and uses the lower of its requested rate and the negotiated ceiling. The 1 FPS floor leaves margin under the receiver's five-second idle timeout. The receiver advertises and enforces a ceiling of 9 FPS or the lower config rate, with a single cancellable scheduler across reconnects.

The RKNN backend accepts `RKNN_TENSOR_UNDEFINED` only on an exact `[1,cells,channels]` shape for the corresponding YOLO raw6 head, matching the metadata queried from the kit. The detector treats these heads as cell major and retains existing quantization, stride, storage and decoder validation. Blocked formats and a flat head with reversed axes fail the factory. The simulated detector ABI suite is registered in CMake and the direct host test runner. The runner also hashes the sender sources, requirements and Python tests.

## Regression evidence

| Command or check | Before the fix | After the fix |
|---|---|---|
| `python -B -m unittest discover -s tests/python -v` | 16 tests with 4 failures and 1 error. Low rate was accepted, the pending connect was not reached via cancellable readiness, capture stop set `fatal_error` to `stopped`, the model error entered the reconnect branch, and the preview had no separate read-to-result input. | 16 tests passed. The real TCP loopback worker received a good frame, reported distinct measurements for a sample already 700 ms old, and then stopped on `model_failure` with its original diagnostic. Cancellation, CLI bounds and the near-edge marker/lost status also passed. |
| `python verification/network_work/run_detector_test.py` | `FAIL: blocked native raw6 formats are unsupported` for the exact undefined-format fixture. | `detector backend: flat UNDEFINED heads, 640x480 restoration, and invalid layouts passed (simulated ABI)` |
| MinGW `-fsyntax-only tests/test_network_session.cpp` with C++17, `-Wall -Wextra -Werror -Iinclude -Ithird_party` | `FrameCadence` was undeclared. | Linked `build/test_network_session.exe` with the sources and flags in `server-report.md`. It exited 0 with `network_session: 3 scenarios passed`, including the rate limit and cancellation. |
| `build/test_network_protocol.exe` | Existing unchanged protocol suite. | Exit 0 with `network_protocol: 2 scenarios passed`. |

The native Linux socket suite and physical kit deployment and NPU verification are separate from these Windows results. The fixture test uses a one-byte simulated model and synthetic RKNN outputs. The real six-head metadata and same-input device behavior are tracked in the hardware verification handoff.

## Frozen file SHA-256

```text
96692ce89a9e8866de5d26a114a1478038839a48912d941e2fdbb9ca35e72df5  CMakeLists.txt
c57d4a7d545f1b5c1912e357ddc4c0d9cc775b52e2c8d83fdd7403e6262c65a2  apps/vision_receive.cpp
188726748efb47365901a2f3ee2d386c7a9b0251365caa47c4ac03d85319b1b2  include/rv_perception/network_session.h
31f3f1e9d6536effd6f142f980db84a97949eb543415e67f530b44893dd557e8  scripts/run_host_tests.py
4a4f2ce78befdc3b9944bad07f0b493a4e7e09c8a53569aae1a28c44ab5dfb20  src/detector/rknn_detector.cpp
0190b18899ecf32cc1d8b19a3c58fe97eb41d4b450928107395ee32f11ff39eb  src/network/network_session.cpp
ed6cb22d074138109db80c36e257955b8c7c4ee5c9cbaba80152705607888e35  tests/python/test_live_client.py
3724631735ea8161bc6366513a0be3d2661a2d6bda21f25090ced9f27ad50f12  tests/python/test_live_pixels.py
7e49b049b5e82ff603f6763e705694599691f35c6bca90c2551146adda31682b  tests/test_detector_backend.cpp
cabf83bca57db427aa82fc233081818edcd49a3113dfcffac0d566578151da02  tests/test_network_session.cpp
95701a016265f6686f28b326d3de21fb0e4b235a700b1cb211c1ce370e646317  tools/camera_sender.py
0470b537c4924a3ba6621dcf06e2db4f4be76aa82ae8080bd7ccaf348a68c0c5  tools/live_camera.py
f7020a1a86fbbba3f84a78ad17c57ea0047bf254175171a249ececcafb58cffb  tools/live_client.py
af5181fbc3de9256f30366d772d28d0a2eec0239ab15a9b25d0d75e46aab14f4  verification/network_work/run_detector_test.py
```

## Round 2. Sender output under pipe backpressure

The sender writes each JSON line to a pipe with nonblocking writes, one total one-second deadline and the network worker's existing stop event. On Windows the mode change can return `ERROR_PIPE_BUSY` for a full pipe. That retry uses the same deadline and cancellation check. The worker holds only the current line and raises a fatal stdout diagnostic without reconnecting if the reader stalls. Cancellation before any bytes leave the sender exits cleanly. If part of a line has already been written, cancellation reports the partial-line failure. Console, regular-file and in-memory output still use normal text writes. Stderr uses a bounded best-effort write when redirected to a pipe, including when it shares stdout's consumer.

`python -B -m unittest discover -s tests/python -v` initially ran 19 tests and failed two. The real loopback worker stayed blocked in a prefilled `os.pipe()` after both the stop event and the expected output deadline. The normal pipe test already passed. After the fix, the same command passed all 19 tests. The worker exits cleanly on cancellation, reports `stdout: pipe write deadline expired` without reconnecting when the pipe stays full, and sends one complete, parseable JSON line when the pipe has room.

The separate `build/python_verification.json` contains the unittest command, full output, exit code and SHA-256 of all eight Python inputs. Those hashes were checked before and after unittest and read back against the frozen files. Report SHA-256 `9b5d7001bb46b662725310a0d52f9a54dc0aed33141e6ef83efae29d5ef0599d`. This round supersedes the earlier hashes for `tools/camera_sender.py` and `tests/python/test_live_client.py` only.
