# What each change of 2026-11-30 touches (the owner: look at every situation before fixing one)

Each change, every situation that runs through the same code, and what the full run of 2026-11-30 (08:32) showed.

## 1. A state asked for before its frame is final, answered by backup (Maker::keep / take_kept, later_state, answer_later)

Runs when: a one-board machine asks another machine for its board (a shadow at a mode change or coin, a spoken cabinet
wanted whole, a hand-back), and that frame isn't final on the answering machine yet (a far player's or any late input).

Situations through it:
- One asker, one frame (g23o's first 3 runs): good, 7-16 frames late instead of 190.
- Several askers at one coin, each asking for a different frame (its own frame + 30; machines a frame or two apart): the
  answerer keeps 2-3 frames and makes 2-3 backups, each sent to every machine, not one. Full run g23o: the host's states
  came 140 frames late again, waits 1.3-1.9 s. NOT better than before in that case.
- The answerer re-running a kept frame (rollback): kept again (later_state_again). Seen working (p4 in g23o: 6032, 6034
  taken at 6037 after a re-run).
- A kept frame never final (900 frames): dropped, askers told to ask again; meanwhile this machine's ordinary backups wait
  (backup_due: has_kept). Not seen yet.
- The answering machine stepping aside or leaving with a kept frame: take_kept sends a backup while it is a joiner
  (backup_due's "seated" test is bypassed). NOT tested.
- A joiner's first backup (JoinBases: take/adopt) between a keep and its take_kept: take_kept refuses, askers asked again.
  NOT tested.
- Every-board machines: never answer by backup (no requests). Mixed rooms (one board + every board): the every-board
  machines receive the extra backups. NOT tested on purpose (g24e/g31e have no one-board machine).

Why a far machine's answer is still slow (2026-11-30, read from src/net/session.cpp): the reliable channel keeps at most
kWindow = 256 fragments (~300 KB) in flight, so a 150 ms round trip carries ~2 MB/s at best (internet lines start paced
at 1 MB/s, kPaceStart). One backup ~700 KB: ~0.35 s; at a coin each one-board machine answers 2-3 askers' frames, each
backup to every machine: a second or more to a far one. Options, each to be mapped before choosing:
- A. Every machine asks for the same frame at a coin (ask_at rounded to a common frame): one backup per answerer.
  Touches every one-board ask (shadows at mode changes, spoken cabinets wanted whole, asks again, hand-backs); risk: a
  shadow up to that many frames later (g22o's long-frame fix wants it at once).
- B. A window sized to the line (its round trip times its pace): every reliable transfer (states for joiners,
  spectators, backups, partings, lobby, the cabinet hand-over messages) changes speed on far lines.
- C. Leave it: a far answer comes late, every board goes back to it (correct, a re-run of ~100 frames on far machines).

Chosen: B (the owner, 2026-11-30). What it touches (src/net/session.cpp, Reliable and pump_reliable):
- Every reliable message: a joiner's every-board state (host), one-board backups and board states, partings, kTake/
  kTaken, kStatus/kPlan, spectators' streams (pump_reliable with the spectator caps). Inputs are datagrams: untouched.
- The rates stay as they are and decide the speed: each channel's pace (eased on loss or a rising round trip), the
  machine's uplink cap over every player's channel, the spectators' cap. The window only stops capping below them.
- Near lines (LAN, this PC, round trip ~1 ms): window = rate x round trip stays under the old 256: unchanged.
- The receiver keeps pieces past a gap (Reliable::early): up to the new window, ~2 MB a channel.
- The acknowledgement names every piece of the window (Sack): its size changes: protocol 12.
Tests for it: the far cases (g23o, g23ho, g23lo, g24o/e, g32), joins and spectators (g15, g16, g14, spectate-tests),
a slow lossy line (SPIKEOUT_TEST_LINK=KB,LOSS: onepc-net's slow-link join), the window tests, and every net-case.

Found by the evening's full run (g29o, "no state of it came"): a frame kept (6030), then a request for a later frame (6031)
answered at once, its backup taken: the backups past 6030, whose own then couldn't be made. Now while any frame is kept,
every later request waits too (board_state_when's `backups`), and the waiting ones go in frame order (answer_later).
Situations: several askers at one coin (the usual case: now in order), a joiner's whole state asked meanwhile (kept with
them), a parting (never kept: unchanged).

## 2. Partings and step-asides by backup: REVERTED (not built yet)

Broke g18e (every board, a slow PC stepping aside): the host's boards differed from the others at the next frame. The
step-aside's state was sent "as its backup", which every-board machines do not take as one-board machines do. Taken
out; g23ho's parting pause (the leaver's 5 MB whole to a far machine) is open again.

## 3. Snapshots::save refactored into save_impl (save_from added)

Every rollback snapshot on every machine, backups, JoinBases copies. The path with no copy given is the old code
(same pages, same copies). Unit tests (snapshots, rollback) and onepc (18 cases, every frame the same) pass.

## 4. A late shadow load given up 30 frames after its going back was asked, not a window (~200 frames) later
(written, not built)

Runs when: a shadow's state comes after its frame and rollback is asked to go back to it. Rollback can refuse ("too far
back to go": a shadow loaded at an earlier frame of the same coin is the furthest back it keeps). g27o: refused at 6057,
waited for until 6258, every request for a frame after it held for a run again that never came: the room stood 30 s.
Situations through it: one late shadow (goes back at the next meeting: untouched), several late shadows of one frame
(they go back together: untouched), several of different frames (the g27o case), a parting's late state, a late load
while another going back is under way (rollback's catch-up: the next meeting; within 30 frames). To check: the late
tests (ONEBOARD_LATE_TEST), g23lo, g27o, g16o.

## 6. A capture saved as it runs, sent once final (the owner's choice A, for g6ve)

Runs through it: every board's state for a joiner, a spectator or a machine out of step (the host alone, or shared with
helpers at a frame 45 ahead), one board's all-whole capture, the window's F9 in network play and its recording. Checked:
g6vl (new: the capture after a vanish) 3/3, g6ve 3/3, onepc-net all, spectator suite 7/7, g1 g2 g3 g6 g6v g7 g11 g12 g14
g15 g21 in both board modes. Not run on purpose: the window's F9 save in a network game (no automatic test; the same code
as the recording and gamerun's).

## Where each stands (2026-11-30, evening)

- 1 (states by backup): kept; with B it does what it was for.
- 2 (partings by backup): taken out; g23ho fixed by B instead.
- 3 (snapshots refactor): kept, unchanged behaviour.
- 4 (late load given up after 30 frames): kept; g27o passes.
- B (window sized to the line, protocol 12): kept; all its checks pass.
- 6 (A): kept; all its checks pass.
- The made-packet family: set aside for the next release (the owner); never a hash difference.

## 5. Test-only: net-case g32 (joiner ahead), SPIKEOUT_TEST_SEAT_FRAME (authority, off unless set)

## Full run failures (net-cases, so far) and their likely source

| case | what | from these changes? |
|---|---|---|
| g18e | 2 hash checks differed at a step aside | yes: change 2 (reverted) |
| g27o | room 30 s still, late load refused | made visible by 1 (more late loads come); fixed by 4 |
| g23o | waits 1.3-1.9 s | 1 doesn't help with several askers at different frames |
| g6ve | host 2.3 s pause (every board) | unknown, to check |
| g5e, g24e, g23lo, g23ho, g24o | made packets differ | the open made-packet family (g24e passed before) |
