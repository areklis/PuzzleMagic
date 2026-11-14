# Pilot ladder (Night Walk, tiers 1-2 and a boss)

Data: `Content/Campaigns/pilot.json` (13 steps). Behind a switch (see Switch below); ARCADE stays hidden.
Clear rates below are design targets (T1 ~95%, T2 ~85%), to be confirmed with a balance bot.

| # | Tier | Board | New idea | Goal | Taught by |
|---|------|-------|----------|------|-----------|
| 1 | 1 | 4x4 | first route | 1 route | one 4-hand piece, empty board |
| 2 | 1 | 4x4 | a turn | 1 route | 2 pre-placed hands + upward piece |
| 3 | 1 | 4x4 | two routes | 2 routes | two 4-hand pieces |
| 4 | 1 | 4x4 | closed ring scores 0 | 1 route | decoy left-pointing piece, hint |
| 5 | 1 | 5x5 | HOLD slot | 2 routes | 3+2 and 4+1 rows, hold on |
| 6 | 1 | 5x5 | free play | 100 pts | curated buckets, then random |
| 7 | 1 | 5x5 | reroll relic (1) | 140 pts | rerollBuckets |
| 8 | 1 | 5x5 | holy light (1) | 180 pts | jam clear |
| 9 | 2 | 5x5 | shared-tile bonus | 4 routes | 1-hand fillers, reroll |
| 10 | 2 | 6x6 | clock | 250 pts, 150 s | random tray |
| 11 | 2 | 6x6 | pumpkin bonus tiles | 300 pts | light + reroll |
| 12 | 2 | 6x6 | potions | 5 routes | all bonuses |
| 13 | Boss | 6x6 | The Gravedigger's Vow | 6 routes | 7 pre-placed hands, 12 curated pieces in 4 buckets (2 decoys, 1 upright piece), holy light, hold |

Notes:
- Pieces are max 4 cells (parser silently drops larger), so a 5-wide row needs two pieces.
- Steps 1-4 turn the hold slot off (`holdSlot:false`); steps 5+ turn it on.
- Bonus tiles are only enabled via `bonus` flags (random placement); no pre-placed bonus tiles used.
- Steps 1-5 use `after:"end"`, so running out of buckets without the goal is a fail.

## Boss (level 13)
- Tray ends after bucket 4 (`after:"end"`), no random refills; the Levels card shows a third row "The Gravedigger" in ruby.
- Proven (throwaway Python solver, not in the repo, simulating FindRoutes/clearing, no rotation, any order within a bucket,
  buckets dealt when all three slots are used, hold and holy light ignored): reachable. A winning sequence exists (6 routes: 1+1+2+2 over buckets 3 and 4 after set-up). An 80 s depth-first enumeration found at least 7846 winning placement sequences (288000 nodes, not exhaustive, so the true total is larger and unknown).
- Not proven: the solver is a re-implementation of the rules, not the game's code; bonus tiles, scoring, the hold slot and
  relics are not modelled; difficulty/clear rate is unmeasured; nothing was run in game.

## Wiring later
`FArcadeCampaign::Load(Kind)` opens `<Kind>.json` from `Project/Campaigns/` then
`Content/Campaigns/` (first readable and parseable wins). So `Load("pilot")` finds this file;
add a level-select card plus a switch that calls it instead of `arcade`/`tutorial`.

## Switch
The ladder is campaign 2. The full-game menu shows a NIGHT WALK button (level select card) only when the switch is on:
- `-pilot` on the command line (one launch), or
- console `PuzzlePilot 1` (saved as `bPilotLadder` in the save; `PuzzlePilot 0` turns it off).
Progress is saved as `PilotProgress`; level N unlocks when N-1 is beaten. Dev: `PuzzleUiCard levels` or `-uicard=levels` opens the card without the switch.
