# Let it roll (Bot Theater)

Tick **Let it roll** in the host window (right of Time Limit) and Host: each room plays a
random one of twelve modes (each as likely as the others), and when it's over the next one is picked, shown for a moment
("LET IT ROLL", with what's next up and a countdown of `tournament_pause` seconds, at least 5;
Enter starts it at once, Esc pauses) and started, with new decks. A tournament mode carries on
match by match until the tournament is over, as an ordinary tournament does, and then the next
mode comes up.

Ticking the box (and hosting) starts afresh: a new mode, and any tournament going is moved to
the tournaments folder. Pausing and hosting again with the box still ticked carries on where it
was. Unticking it puts your own room settings back in the window.

## Shared settings

No Banlist, TCG/OCG cards, time limit 120, Master Rules 2020, decks not checked but shuffled,
1 card a draw (sudden death: none), tag duels with split zones and clockwise turns, room name
"Game", no password.
Your own host settings are kept (Let it roll only fills in the window for its rooms).

## The modes

| # | Mode | Starting LP | Starting hand | Tournament |
|---|------|-------------|---------------|------------|
| 1 | Single duel | 10000 | 1 | single elimination, 8 duelists |
| 2 | Match | 4000 | 4 | single elimination, 8 duelists (best of three) |
| 3 | Tag duel | 20000 | 1 | single elimination, 8 teams of two (16 decks) |
| 4 | 4-player free-for-all | 6000 | 0 | 16 decks, four to a duel, the winners go through |
| 5 | 4-player 2v2 | 6000 | 0 | single elimination, 8 teams of two (16 decks) |
| 6 | 4-player 1v1v2 | 10000 | 0 | none: one duel (4 decks) |
| 7 | 4-player 1v3 | 6000 | 0 | round robin, 3 solos against 3 teams of three (12 decks) |
| 8 | Five-a-side | 50000 | 0 | none: one duel (10 decks) |
| 9 | Speed Square (SPEED_SQUARE.md) | 6000 | 0 | 16 decks, four to a duel, the winners go through |
| 10 | 3 a side (THREE_A_SIDE.md) | 3000 (centre players 6000) | 0 | single elimination, 8 teams of three (24 decks) |
| 11 | Solo/group (FOUR_PLAYER.md, Tournaments) | 2000 (1v3: solo 4000, team 1000 each; 3 a side: centre players 4000) | 0 (one-on-one: 1) | single elimination, 4 entrants of a solo deck and a team of three (16 decks): the first round 1v3, then one-on-one, 1v3 or 3 a side by pairing |
| 12 | Sudden death (matches, no draws, 10-turn limit) | 1 | 10 | single elimination, 16 duelists (best of three) |

The solo/group tournament's matches follow the rules of the single duel (1), 1v3 (7) or 3 a side
(10) mode, whichever room the match is played in, apart from the starting LP.

Sudden death is the match tournament (2) with 16 duelists, 1 LP, 10 cards to start and no card
drawn in the Draw Phase (effects that draw still do). With no draws a deck never runs out, so
each duel has a 10-turn limit: one still going when turn 11 would begin is a draw. A drawn
duel counts as a draw in the match (the match then goes on as usual: a duelist needs two wins,
or one win and two draws); a match with no winner is played again, as any tied tournament
match is (and after a few tries decided by a coin flip).

## How it's built

`BotTheater` (`gframe/bot_theater.cpp`): `roll_modes`, `ApplyRollSettings` (fills in the host
window before each room is hosted), `RollNextMode` (the screen between modes, state
`TOUR_NEXT_MODE`); each mode's starting LP, hand, cards a draw and turn limit are in `roll_modes`
(the turn limit is applied by `SingleDuel`, through `BotTheater::TurnLimit`). `bot_theater.conf` keeps `let_it_roll`, `let_it_roll_mode` and
`let_it_roll_fresh`. The bot script gets the mode's tournament settings and, for a new mode,
`--fresh-tournament` (put the current tournament away first).
