# The room timing plan: a far player doesn't slow the others

The owner's goal (2026-11-26): a player with a high ping must not slow or worsen the game for the other players. Not a
patch: one plan for the whole room's timing, replacing "every machine level, each one's input delay from its furthest
player" (tools/delay_tuner.hpp, tools::TimeSync, NetPlay::lead).

## What can't be avoided

Machine i stamps its buttons D_i frames ahead (its input delay: its own player's lag) and runs its game o_i frames ahead
of the room's clock (its offset; today every o is 0: time sync keeps the machines level). Its buttons for a frame reach
machine j T_ij frames later (half the round trip). Machine j is then L_ij frames past that frame and has guessed them:

    L_ij = T_ij + o_j - o_i - D_i        (L <= 0: on time, nothing guessed)

For each pair, L_ij + L_ji = round trip - D_i - D_j, whatever the offsets. The round trip has to be paid every frame,
as input delay (the sender's lag) or as guessing (the receiver's rollbacks: re-runs, its CPU, and the late player's
moves corrected on its screen). Offsets choose who pays.

## Who pays today

Every machine level (o = 0), and every machine's delay set from its furthest player (with rollback: half that distance,
at most 2, then raised by its hitches). So a far player C is guessed by everyone (rollbacks and corrections on every
screen, every PC re-running its frames), and everyone's delay rises with C's distance.

## The plan (as built, the owner's simplified choice, 2026-11-26)

Each machine gets a delay D_i and an offset o_i, chosen together for the whole room by the authority:

- From: every pair's round trip (each machine reports its round trips in its status) and each way's jitter (measured
  where the buttons arrive: their 95th percentile lateness less its median, over ~60 s; Status::jitter). The round
  trip halved is exact for how late buttons come on average, whatever the line's two ways: time sync goes by the same
  half, so the games sit apart by just what makes up the difference. Jitter is what the average hides.
- Rule (hard): no machine guesses further back than rollback's window (12 frames; 0 without rollback), the way's
  jitter included: past it, that machine would wait and the room with it.
- Choice: the least cost, cost = sum over players of weight_i * D_i (their own lag) + sum over machines of weight_j *
  kGuess * (furthest back j guesses: its rollbacks' depth and its screen's corrections), weight_i larger the more
  central player i is (the smaller its median distance), so a far pair's cost goes to its far end: the far player.
  (A soft cost past each machine's "room" is in the solver too; with the room set to the window, as now, it never
  applies.)
- Result, three near players and a far one: the near ones keep delay 0 and see the far one on time; the far one's game
  runs ahead (its buttons leave early), its PC guesses the others; past the window, the rest is its own delay.
- Not measured (the owner's choice for now): how far back each PC can afford to guess. It swings second by second and
  on one loaded PC read 1 frame, which put the near players on delay; a PC too slow for its guessing is the
  slow-player steps' (frame skip, one board, stepping aside), which act on it alone. To be measured again once tried
  on separate PCs.
- Who solves it: the authority, every 2 s, on a thread of its own (~15-30 ms; never the game's or the window's
  thread); sent to every machine (kPlan). The first plan, and one when the players change, at once; otherwise a plan
  only once it comes out the same twice and costs kBetter less; each machine's offset moved at most kReach (2) frames
  a change (a far player moved 11 frames at once and the room waited ~1 s); each way's jitter margin moved only when
  the measure differs by over 2 frames (on one PC the measure swung, and the far player's delay went 2 to 13).
- Using it: a machine's input delay moves a frame a second toward its D (no plan yet: the starting delay,
  DelayTuner::base; the tuner's trials are gone); time sync aims for o_me - o_them apart (NetPlay::lead); the room's
  frame (catch-up, seat frames, SlowPlay) and frame skip's "behind" taken back to the room's clock.
- Reports: the window's game stats carry "room_plan" (plans this game, the last one's delays and offsets, each seat's
  lateness here: samples, median, 95th percentile): real players' lines to tune from.

## Limits

- One offset a machine: with two far players far from each other too, not every pair can be ideal; the plan gives the
  least cost.
- A player further than the rollback window (12 frames, ~200 ms one way) still gets more delay.
- The cost weights (a, and how centrality weighs) are a judgement: chosen so near players' lag and corrections come
  first, then tuned with measured runs.

## Network effect

A protocol bump (kProtocol 8: kPlan; round trips, rollback room and jitter in kStatus). The game itself is the same on every machine (only
when each machine runs each frame changes): the hash checks prove it.

## Tests

On one PC: SPIKEOUT_TEST_LATENCY per machine (each holds its own datagrams) with bots, three near and one far, and two
far: each player's delay, guesses (rollbacks) and corrections, against today's plan; hashes equal. Over the internet:
December (Codespaces).

## Built so far (2026-11-26, uncommitted)

- tools/room_timing.hpp (`RoomTiming::solve`, unit tests in tests/test_delay.cpp): the plan, ~15 ms for four
  machines. A machine's guessing is counted by the furthest back it guesses (once a machine, not once a pair: counted
  per pair, the far player's guessing looked three times as dear as its lag and it was given the whole distance as
  delay). Three near players and one 12 frames away: room 12 → it runs 6 ahead, no delay; room 8 → 2 ahead, delay 4;
  room 3 → delay 9 (it can't guess); the near players untouched in every case.
- src/net/session.cpp (kProtocol 8): kStatus carries the rollback room, the round trip to each seat and the measured
  lateness of each seat's buttons; kPlan (the authority's, sent at once the first time and when the players change,
  otherwise only a plan better by kBetter twice in a row, sent again every 5 s).
- tools/net_frame.hpp `RoomPlanner` (the window and gamerun): the room (spare time over a wrong guess's cost a frame,
  again_ms times how often guesses are wrong; moved slowly, a frame less at once on hitches), the plan, the delay a
  frame a second toward it. No plan yet: the starting delay (DelayTuner::base); the tuner's trials are gone (the owner,
  2026-11-26: "why need the fall back").
- NetPlay::lead and room_frame aim for the plan's offsets (time sync keeps each machine its offset from the others).
- Measured (issue22.ps1 -AutoDelay -Lat 9,150: a fourth machine 150 ms out, its replies quick; bots, rollback 12):
  today's: every machine delay 2, the room's longest wait for inputs 1.3 s; the plan: the three near ones delay 0,
  the far one 8 (its own), longest wait 0.14-0.19 s, all hashes equal.
- Tried and taken out: correcting the model's trips by each machine's measured lateness. Lateness mixes the trip with
  how far apart the two games run at that moment (each PC's clock its own: the two ways of a line can't be told apart),
  so the plan chased its own changes: the near players' delay rose to 5-9. The measure stays (NetPlay::late_p90, in the
  status); the right use of it: a controller on each machine's offset (the plan's lateness for its buttons as the
  target, the measured one as the reading, a small gain), not a change to the model. Next.

### Results on the final build (2026-11-26)

- Jitter measured and reported, NOT planned from (the owner's choice until real players' reports and the internet
  tests show its size; ROOM_PLAN_JITTER=1 plans from it, for tests). Planned from, on one PC: the four-window test
  (net-window-matrix auto x4) gave everyone 5-15 frames of delay, its slowest second 2 frames a second; the far-player
  test's far player drifted 0-7 frames.
- issue22.ps1 -AutoDelay -Lat 9,150 (three near players, one 150 ms out; bots, rollback 12), all hashes equal:
  before the plan every machine delay 2, the longest wait for inputs 1.3 s; with it the near players 0, the far one
  0 (its game runs ahead instead), the longest wait 0.24-0.32 s, 2 plans in the game.
- net-window-matrix every,one,one: slowest second ~30 frames a second, 17-19 slow seconds; auto x4: 12-17, 31-48 slow
  seconds: as before the plan (many windows on one PC). The full local list passed before the jitter was taken out of
  the plan (every suite the same).
- Tried and taken back (2026-11-26): time sync holding a machine back only from 3 frames ahead (firmly from 8) instead
  of 1 (4), so near players wouldn't wait for a far one that can't keep its place. The owner's three windows with bots
  in all three (FAR 150 ms) ran at ~50 frames a second either way, the near ones slowed on the same 1,400-1,900 frames
  a minute: not time sync's doing. The PC itself was short: three windows each running every cabinet, every window
  re-running ~1,750 times in 5 minutes (8,500-9,900 frames run again each), all three over a frame's time at times.
  The old rule kept (tuned with evidence for bots, 2026-11-06).
