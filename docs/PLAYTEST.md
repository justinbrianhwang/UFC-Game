# Playtest guide

A short, repeatable session for 3–5 players who have never seen the game. The goal is to find
out what is hard in the **first fight** and what makes people want a **second one** — not to
teach them. Watch, take notes, and only help when someone is completely stuck for more than a minute.

## Setup (2 minutes)

- Latest release build (Windows zip or Ubuntu `./run.sh`), a keyboard, and one gamepad if available.
- Delete or rename the profile so every tester starts fresh:
  `%APPDATA%\UFC_Championship\profile.txt` (Windows) or `~/.local/share/UFC_Championship/profile.txt` (Ubuntu).
- Default settings: **Controls = SIMPLE**, music on.
- Say only: *"It's a 2D MMA fighting game. Play it however you like. Please think out loud."*

## Session (about 20 minutes)

| Step | Tester does | Observer notes |
|---|---|---|
| 1 | Opens the game, picks a mode on their own | Which mode first? Did they open HOW TO PLAY? |
| 2 | First fight vs the computer (they choose the difficulty) | Time until the first landed punch. Did they find guard, kicks, special? Did they understand stamina? |
| 3 | Second fight, any mode | Did they *want* to play again? What changed in how they fought? |
| 4 | Championship bout 1 | Did the ladder / scouting report make sense? |
| 5 | (If two testers) Versus, best of two | Key conflicts on one keyboard? Who won and why? |
| 6 | Switch to PRO controls in SETTINGS, one fight (optional) | Preferred scheme? |

### What to write down while watching

- Moments of confusion (what they were trying to do, what happened instead).
- Inputs that "did nothing" or felt delayed — note the key and the situation (mid-combo, after being hit, low stamina).
- Dodges / blocks they believed worked but did not, and hits that felt unfair.
- The first time they smiled, swore or leaned forward.
- Whether they read the bottom key strip, the loading tips or the scouting report.

## Questions afterwards (5 minutes)

1. What was the hardest thing in your **first** fight?
2. Was there a moment where the game did something you did not expect? What did you press?
3. Why would you play a **second** fight (or why not)?
4. Which felt better: punches, kicks, defense, or the special move? Which felt worst?
5. Was the computer too easy, fair, or too hard at the difficulty you chose?
6. (Versus) Was sharing one keyboard comfortable?
7. One thing you would change first?

## Collecting results

Copy this table once per tester:

| Tester | Mode first | Difficulty | Fight 1 result | Fight 2? | Hardest thing | Unexpected moment | Change first |
|---|---|---|---|---|---|---|---|
| A | | | | | | | |

Look for problems mentioned by **two or more** testers — those decide the next version.

For balance numbers, compare with `docs/BALANCE.md` (AI vs AI simulation, reproducible with
`balance_sim`).
