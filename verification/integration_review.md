# Final portable integration review

**Approved for portable integration.** Both findings below were resolved in the final source. The reviewer independently ran the two updated tracker executables and observed 8 plain and 9 ReID scenarios pass.

## Findings from the initial integration snapshot

1. **Important — preserve confirmed IDs when an occlusion starts with missing appearance.** The reviewed `third_party/bytetrack/BYTETracker.cpp:232` only preserved overlapping active/lost pairs when both had stored embeddings. Two independently confirmed IDs at x=100 and x=102 with embeddings e0 and missing, followed by a single e0 observation at x=100, remove the second ID during duplicate cleanup. The appearance assignment already identifies the observed ID. Missing crop appearance is a supported state. Keep the independently confirmed lost ID eligible for reactivation and test the missing-feature version of the existing overlap case. Plain ByteTrack keeps its reference duplicate-removal behavior.
2. **Important — bound work across valid public tracker configurations.** The reviewed `src/tracker/bytetrack_tracker.cpp:97` accepted almost 2⁵³ nominal prediction steps inside the lost timeout. One active track, a direct factory configuration of one billion nominal FPS and a 1-second gap trigger one billion covariance predictions in `third_party/bytetrack/STrack.cpp:62`. The JSON camera FPS cap still allows an excessively long timeout. Apply a documented bound to the maximum nominal steps per timeout in the shared validator, and test the boundary through the factory and rejection through JSON.

## Cross-component checks

The stream loads each tracking backend from its configuration, passes the selected detector floor into the existing YOLOv8s factory and forwards camera sequence and capture time into the adapter. The pipeline suppresses centers on lost objects. The tracking replay sends optional recorded embeddings through the real tracker and marks replay observations as recorded. The CMake and direct host build lists include the core, LAPJV, Kalman and OSNet sources. The direct runner also builds the synthetic RKNN ABI test.

The revised association tests cover tentative appearance rejection, tentative ambiguity, confirmed appearance precedence and occlusion when both templates exist. The correlated-covariance gate regression and six-frame upstream fixture address both original evidence gaps. The OSNet reviewer assessed the physical-output descriptor changes separately. These reviews address host integration. Board inference, real identity accuracy and target throughput have separate verification requirements.

The reviewer ran `build/final/tracker_replay.exe tests/fixtures/tracking_detections.jsonl --reid` against the recorded fixture without embeddings. The command exited 0 and emitted six records. ID 1 survived the low-score rescue and short gap, the lost record had null center and detection confidence, and ID 2 appeared after timeout. Every emitted object used the recorded ReID source.

The revised shared validator at `src/tracker/bytetrack_tracker.cpp:99` caps the configuration at 256 nominal prediction steps, using the same nominal duration expression as the adapter. The public header and tracking guide document this bound. The factory regression accepts 256 and rejects the next fraction and billion-FPS example. `tests/test_config.cpp:31` also checks a JSON fixture above the limit.

The frozen duplicate guard at `third_party/bytetrack/BYTETracker.cpp:231` now preserves both independently confirmed identities in ReID mode, including when one has no appearance template. The overlap regression checks lost output and same-ID reactivation with both a similar and a missing embedding. The plain tracker retains its upstream behavior. Final focused runs of `build/test_bytetrack.exe` and `build/test_reid_association.exe` both exited 0. The broader host suite and publication verification are handled separately by the integration owner.
