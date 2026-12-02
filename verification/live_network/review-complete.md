# Live-network handoff review

Reviewed the sender, receiver, run instructions, test evidence and deployment scripts against the approved live-network plan. This review uses the original directory manifest and SHA-256 records because the project has no Git history.

## Application and hardware

- The previous five protocol/UI findings, the receiver rate cap, and the pipe-backpressure shutdown finding have been addressed. The two correction reviews cover numeric IPv4 connection setup, stop-aware output and clock domains. A real Windows subprocess check confirmed cancellation after a partial write to an undrained pipe.
- The full Windows host report records 11 suites and 460 input hashes. The separate Python report records 19 passing tests and eight input hashes, including the later Python-only change. All input hashes matched with the explicitly superseding Python results applied. The native Ubuntu record reports 10 of 10 CTest tests passed, including Linux socket I/O. The ARM receiver binary SHA-256 is `bf0efd2208a182cb1beed3927c73d5215141eec59c4f42360befa460e9069409`.
- The real NPU probe used a 640×480 Logi image. It found one detection at 0.411705 confidence and obtained one finite, unit-normalized, 512-value OSNet feature. The probe explicitly called OSNet on that box. Its score was below the production 0.5 high-detection threshold and the 0.6 new-track threshold. The live receiver subsequently returned actual track IDs.
- In the 60-second run, all 208 replies had increasing frame IDs and source timestamps within one session. The summary records 3.45 FPS, RTT p50/p95 234.8/394.9 ms, kit processing p50/p95 130.1/220.3 ms, 1,356 overwritten capture frames and zero connection errors. The reconnect trace has seven ordered replies before the forced TCP drop and 17 in a new session. The four empty results in its second session do not establish a controlled empty-room test.
- The operator guide identifies the observed DirectShow device and index and gives native ARM build, launch and shutdown commands. It documents the exact 640×480 restoration, per-session IDs, clock domains and output behavior. Numeric measurements of ID switches require labeled footage. Manual coverage of two people crossing, controlled occlusion or a physical USB unplug must be stated separately according to the evidence available.

## Publication

At the first review all 464 entries in the G-drive manifest matched the destination bytes. Before publishing, the original manifest in staging and the destination manifest both had SHA-256 `2b211df09d71ca63fbac09742331b1b6ee053d0c3a532d9521e34915a0c9f23a`.

The first version of `publish_live.py` reread the destination manifest as its baseline. A later legitimate destination update to both a file and its manifest could therefore be overwritten. That version also reconstructed the release list from only those files still needing a G-drive copy. Retrying after a partial copy could drop earlier successful copies from the final kit archive. Both findings were reported before publication. The final source-sync and backup receipts belong with the release evidence.

## Pending evidence at review time

The five-minute GUI run was in progress when this report was written. The integration owner will verify actual elapsed time and review the summary, including frame count, percentiles, overwritten frames and reconnects. The board's one-second sampler had observed a process RSS high-water mark of 18,780 KiB after 144 samples. This interim value covers the receiver's resident process memory; the final report should identify the sampling interval and the exclusion of kernel and NPU buffers. The user agreed to try exit/reentry and a brief occlusion, but physical scene events have no labeled ground truth in these measurements. The two publication corrections, G-drive copy receipt, and final kit checksum receipt were pending.

## Final scoped verdict and completed live run

Both publication findings are resolved. The publisher verifies the SHA-256 of the original manifest, checks all original destination entries and requires an absent target for each new payload path before the first copy. It freezes the complete delivery list and backup directory before writing to the destination. On retry it rechecks staging, accepts only original or intended destination bytes, reuses the original backups and skips already completed replacements. The kit packager reads that same complete list, compares it with the completed report and verifies the bytes of each delivery member. All five hashes in the correction handoff matched. The three temporary-target regressions exercise the edited-manifest case, a deleted original, and recovery from interruption through creation of the complete archive. No new critical or important regression was identified in this scoped review.

The final GUI summary records **1,071 frames in 300.339 seconds**, 3.57 FPS. Request RTT p50/p95 was 260.25/439.25 ms, read-to-result p50/p95 was 290.44/489.20 ms, and kit processing p50/p95 was 62.02/212.79 ms. The single session produced 67 object observations and 3,492 capture-slot overwrites, with zero connection errors and no fatal error. Both live runs used the requested 5 FPS ceiling and achieved approximately 3.5 FPS.

The receiver's process RSS high-water mark was 18,780 KiB across 402 samples over 416.57 seconds, at a nominal one-second interval. Last observed RSS was 17,876 KiB. These process figures exclude kernel and NPU buffers. SIGINT produced exit code zero, the receiver process exited and the temporary smoke image was removed on the kit. Physical camera unplug, two-person crossing and ground-truth identity accuracy remain unverified.

This is the pre-publication review. The G-drive and final kit checksum receipts are produced by the subsequent copy and verification steps.
