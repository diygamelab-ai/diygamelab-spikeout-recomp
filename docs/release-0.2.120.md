# 0.2.120 local integration candidate

This candidate incorporates the 0.2.119 Mikhail entry artwork (base `0fc1a56`), the DIY cabinet preparation before player removal (`500c7ea`) and hosted Network Play lobby recovery (`9e4767a`). All changes and packages remain local; publication and an upstream PR require separate authorization.

The isolated lobby feature is also available as `873fc6d` on `codex/lobby-recovery`. The full candidate is on `codex/release-0.2.120`; use this integrated branch for subsequent packaging. Do not combine the old 0.2.115 Windows package with this candidate or label it 0.2.120. Windows needs its own native build and verification on the designated PC.

## Lobby behavior

A successfully registered Network Play host retains its latest offer and listing state. If the lobby socket closes, its existing network worker reconnects with 1, 2, 4…30-second retry delays, using the existing hello/host/takeover/update messages. It restores the latest state instead of replaying queued obsolete updates. Leaving the room cancels recovery. Guests, room browsing and Arcade Link retain their original retry policy.

No additional resident process, relay or worker thread is introduced. The normal 30-second lobby keepalive is retained. Registration, stalled writes and unanswered keepalives have bounded waits. A live socket reporting `no game offered` also re-registers its offer. A returned replacement code is propagated to the window and headless host.

The server only retains started-room takeover information temporarily. A waiting room, server restart or expired retained record may produce a new code. Recovery restores availability, without promising a permanent room code or instantaneous recovery during an internet outage. Existing game sessions, seats and player connections are not restarted by lobby recovery.

The server source, wire protocol (16), Session implementation, game state, original recording implementation and recording format are unchanged. Compatibility checks concern Original-course rooms using matching ROMs; DIY-only content still requires compatible DIY builds.

## Validation

- Integrated CTest: 19 tests passed in the initial run; the twentieth (`lifter_tests`) had not been built. Built that target and reran it successfully: 20/20 individual tests now passed, including the original recording boundary and training delivery checks.
- Eight libcurl fault cases pass: public/private recovery, failed upgrade, registration timeout, live missing registration, cancellation, destruction, unconfirmed offer, guest and Arcade Link exclusions. Public/private recovery coalesces 10,000 disconnected updates and confirms backoff and cleanup.
- Official upstream 0.2.1 macOS ARM64 binary: candidate host/original guest and original host/candidate guest both joined through the normal internet lobby. The official binary has no local-lobby override; the initial local-server attempt was discarded and replaced by the real-lobby check.
- A test-only TCP CONNECT fault proxy closed only the candidate host's encrypted lobby connection, leaving game UDP connections alone. Re-registration completed in 2.23 seconds, retained the started room code, and allowed another official 0.2.1 player to join. Original existing guest: 2,955 matching settled inputs and 69 matching available nonzero RAM hashes across the run; new guest: 539 inputs and 9 hashes. Reverse direction: 489 inputs and 6 hashes.
- The candidate had 26 threads both before and after the disconnect. RSS around that immediate recovery increased from 2,284,784 to 2,295,264 KiB; this is a short application snapshot, not a leak or peak-memory determination.
- Actual unmodified Worker run locally: a listed waiting room recovered in 1.26 seconds, with its session/seats/taken/public state retained and a new room code returned. Private rooms stayed absent from public lists.

Resource comparison, final package verification and local evidence paths are recorded in the local handoff. These are same-Mac short tests, not a cross-machine/WAN gameplay, low-spec hardware, Windows or long-duration soak certification. The real lobby uses the internet, while the game peers in this test used their local network route. A complete internet outage may also interrupt gameplay independently of this lobby-only repair.

## Resource samples

Official local 0.2.119 package versus integrated 0.2.120, alternating two runs each. Same Mac, Original course, two-seat host started alone, every-board mode, 12-second warmup after registration and 20-second measurement, mute/voice off/Train Bots off. CPU is process CPU time divided by elapsed time (100% means one CPU core); RSS and thread counts are sampled endpoints. Proxy counters measure encrypted lobby payload, excluding game UDP. These samples do not isolate rendering or allocator variation.

| Build/run | CPU | RSS KiB start → end | Threads start → end | Lobby bytes up / down |
| --- | --- | --- | --- | --- |
| OldA | 32.55% | 1,014,880 → 930,912 | 24 → 23 | 32 / 28 |
| NewA | 35.05% | 1,008,784 → 1,029,488 | 23 → 24 | 32 / 28 |
| OldB | 34.55% | 1,007,280 → 908,528 | 22 → 23 | 32 / 28 |
| NewB | 25.70% | 1,012,592 → 912,176 | 24 → 23 | 32 / 28 |

OldA/OldB are 0.2.119; NewA/NewB are 0.2.120. All four windows had zero new lobby connections. CPU ranges overlap (old 32.55–34.55%, new 25.70–35.05%); no consistent increase is demonstrated, and these samples do not establish a CPU improvement. All runs maintained 57.52 frames/second overall and ended with Faults: 0. Short samples cannot establish long-term memory stability.

## Final local checks

A second actual-Worker fault check restored a started public room, preserving its current code, session, seats, taken count, started flag and difficulty. The earlier waiting-room replacement code was correctly retained once that room started.

Both release ZIPs pass `unzip -t`. The extracted ARM64 app passes `codesign --verify --deep --strict`; executable version, Info.plist and ZIP name all say 0.2.120, and `--protocol-info` reports 16. The debug-symbol UUID matches the executable. The extracted app runs 620 frames at 57.52 frames/second overall, Faults: 0, and closes normally. All test-owned game/proxy/Worker processes exited and checked listener ports were released. User services/settings were not changed.

Main ZIP SHA-256: `9df22cdf1cbdb8633c42945bc9ed30b4bceeac9c2a858b3cf9a2c22f6800bc55`.
Debug ZIP SHA-256: `f3b9822b1a18af134e0d7cdecf79c4da6976649e99e70df75de6f15121b4fcbd`.

The owner checkout's `out/diygamelab-0.2.120/` contains identical ZIP copies and a local verification handoff. This is a local review candidate, not a published release.
