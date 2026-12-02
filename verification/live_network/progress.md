# SDD ledger — plan: C:/Users/ADMIN/RV_PERCEPTION-plans/2026-12-02-live-network-plan.md

Spec: C:/Users/ADMIN/RV_PERCEPTION-plans/2026-12-02-live-network-design.md. User authorized implementation and preview ID/center. Logi remains on laptop. Kit is pico@10.10.61.244 Ubuntu ARMv7/glibc2.35, native build cache already exists at /home/pico/RV_PERCEPTION/build/rv1106. No stored credentials in project.

No Git repo: use isolated staging at C:/Users/ADMIN/RV_PERCEPTION-plans/live_network/RV_PERCEPTION and checksum/backup publish. Git SDD scripts cannot apply; this ledger/briefs/reports replace git artifacts. Original G: source remains unchanged while staging.

| Tasks | Shared contract/files | Finding/ruling |
|---|---|---|
|1 C++/Python protocol|header48 + JSON handshake|Fixed !4sHHHHIQQIIII, same hello/start/ready/result fields in task brief|
|2 IO ->3 session|POSIX sockets vs portable bridge|Keep byte protocol/session portable; Linux IO tested on kit, not falsely on Windows|
|3 ->4 runtime|Perception/reset_session/factory|Model context survives reconnect; tracker reset and new session ID; source-relative time only|
|4 ->5 sender|hello geometry/rate/result|One in-flight; no public bbox, overlay exact sent image|
|5 ->6 live|capture timestamp/index/GUI|Verify Logi index; read-completed time is not sensor capture|
|1 self|encode/decode bounds|No conflict; exact byte fixtures rather than self-roundtrip only|
|2 self|partial IO/deadline|First byte wait5s; remainder header+body share1s deadline; no per-read reset|
|3 self|old schema/network clock|Strip old schema/capture fields; move IDs into envelope; retain old serializer for old apps|
|4 self|NPU smoke before live UI|Single-image smoke client provided by root; real NPU output required, not replay|
|5 self|latest slots/UI|GUI main thread, capture/network workers; no image recording by default|
|6 self|deploy/evidence|Source checksums and backup; no firmware/services changes|

Ruling: no need to repeat full unchanged baseline; existing8 host suites and native ARM build/replay were verified. Added3 640x480 mapping regressions pass: geometry16. Geometry production unchanged, source640x480->320x240+pad40->original tested.
Ruling: root owns Python client/protocol/GUI, camera identification and NPU diagnosis. One implementation subagent owns C++ server/session/factory/CMake/tests. File boundaries avoid conflicting implementations. Independent read-only review after code.

Task A: in progress — C++ network/server/session.
Task B: in progress — Python protocol/client/preview.
Task C: pending — kit NPU smoke, native tests/build and live validation.
Task D: pending — final review, publish G:/kit, launch instructions and results.

2026-12-03: user updated kit IP to 192.168.1.89. Logi DirectShow index1 (046D:0825) verified at640x480. Native metadata shows exact UNDEFINED rank3 raw6; narrowly supported by detector with ABI regression. Full Windows C++ suite11 passed and Python16 passed. Native source update31 files checksum-verified; backup /home/pico/RV_PERCEPTION-backup-live-20261203_010235. Native CMake build running parallel1.

Task A/B: fix round1/5: 5 original findings plus cross-session rate cap and ABI accepted by scoped reviewer. New stdout-backpressure shutdown regression remains. Ruling: stop-aware, bounded JSON writes are necessary to uphold timed/cancellable headless operation; retain complete JSON in normal operation, fail explicitly on sustained downstream backpressure. Address in round2 rather than leave a known shutdown hang. No C++ recompile needed for Python-only change; separately hash and run all Python tests, retain full host C++ evidence for unchanged inputs.

Task A/B: fix round2/5: stdout-backpressure regression addressed, 0 open. Python19 passed independently by implementer and root; separate exact8-input hash report build/python_verification.json. Reviewer independently reproduced cancellation on a real undrained child stdout pipe with a128KiB line; process exited before draining. No new Important/Critical regression. Task A/B: complete (no Git; exact hash reports, review clean). Full native build has linked vision_receive; test targets continue.

Task C: complete. Native build exit0, CTest10/10 passed. ELF32 ARM hard-float receiver SHA bf0efd2208a182cb1beed3927c73d5215141eec59c4f42360befa460e9069409. Explicit real Logi probe1 detection0.411705 +1 finite normalized OSNet512 feature. Live60.32s:208 frames3.448FPS, zero network/fatal errors. Proxy10.37s:24frames,2 result sessions,1 intentional disconnect, recovered. GUI300.34s:1071frames3.566FPS, zero network/fatal errors. Root checked actual durations >=60/300. Process VmHWM18780KiB over402 samples/~416.57s, kernel/NPU buffers excluded. SIGINT exit0 and no remaining receiver. Remote temporary RGB removed. No quantitative identity/scene GT or physical USB unplug claimed.

Task D: final review wave in progress. Two publication findings accepted: freeze independent464-entry original manifest; immutable delta + atomic per-file publication/retry/backups. Implementer is fixing publisher helpers only with temporary-target tests. No production changes. Final artifact synchronization pending. Ruling: preserve staging and evidence because there is no Git history to recover it from; do not delete this plan's only durable record.

Task D: final fix wave complete, scoped review clean. Root independently ran3 publication regressions: all passed after required sandbox escalation (default sandbox denied temporary directories). Original464-file baseline immutable, complete retry delivery plan, atomic replacement/backups and exact byte archive verified. Reviewer checked5 frozen hashes and appended actual300s/RSS evidence. Application, tests, docs and release evidence are ready for publication. Final G/kit receipts will establish synchronization; no additional source changes are required.

Publication preflight found historical verification/integration_changes.json absent from original manifest by the prior publisher's explicit generated-receipt exclusion. Source and target both SHA fa61f80d85651042dde454a0effa9ed206f836f39dc0c915513987404268aa86; no G writes or immutable plan occurred. Ruling: preserve that old receipt and exclude it from this release payload/manifest as before, rather than infer a new baseline or overwrite an unrecorded target file. Small operational helper correction + temp-target preservation regression requested; application source unchanged.
