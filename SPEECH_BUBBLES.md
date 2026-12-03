# Speech bubbles (Bot Theater)

In bot rooms there's no chat during the duel: each bot's line comes up in a speech bubble,
only as big as its words, for a few seconds (longer for a long line) before it fades.

**Speaker places.** Each bubble comes up in a speaker place on the screen, and a place shows
one line at a time:

- **One-on-one and match duels:** one place each side, under the speaker's portrait (the near
  player's at the top left, the far player's at the top right).
- **Tag duels:** each side of the screen has two portraits, one from each team (the far team's
  on top), and the two share that side's place: the bubble hangs under the bottom portrait.
  For the bottom portrait the tail points straight up at it; for the top one it comes out of
  the bubble's outer top corner, runs up beside the bottom portrait and bends in to point at
  the top one's outer side. The top portrait's bubble is tinted blue and has square corners, so
  the far team's lines look different from the near team's.
- **Four-player duels:** one place per player, the bubble coming from their portrait
  (FOUR_PLAYER.md).
- **Five-a-side:** one place per team, beside the field, with the speaker's name and picture
  (FIVE_A_SIDE.md).

**What the bots say.** A summon line whenever they summon a monster, an attack line whenever
they declare an attack ("welcome" for a direct attack, "attack" for an attack on a monster),
"newturn" and "endturn" lines as their turn starts and ends, and at the end of the duel a
defeat line ("ondirectattack") and a victory line ("directattack"). The summon, attack and turn
lines are only shown if their speaker place is free (and a "newturn" line only half the time:
the bot says one on a coin toss): if a line is still showing there (or
waiting), they're skipped. Defeat and victory lines are never skipped: they wait a moment for
the line showing.

- **Turn lines:** the player whose turn it is says a "newturn" line as it starts (not on the
  duel's first turn) and an "endturn" line as they go to the End Phase (so it shows before the
  next player's turn starts). In tag duels the partners hand over to each other instead: when a
  team's first player ends their turn they say an "endturn" line, and when its second player
  starts theirs they say a "newturn" line. With clockwise turns each team plays twice in a row
  after the first turn, so the first player is whoever plays the first of the two (the duel's
  opening turn is played alone and gets neither line); in the usual order it's whoever played
  the team's first turn (the bots work out the order at turn 2, so the duel's opening turn gets
  no line here either).
- **{3}:** in a "newturn" line, the player who played the turn before; in an "endturn" line,
  the player who plays next (with clockwise tag turns, that's the partner either way); in any
  other line, the speaker's tag partner (in duels with no partners, a line without {3} is said
  instead if the list has one, else "my partner").
- **Who the lines name in tag duels:** as in five-a-side, the opponent directly across from the
  speaker (the other team's player whose portrait is on the same side of the screen): in attack
  lines (with split zones, an attack on a monster names the owner of its half), in {2} of the
  turn lines, and in the victory and defeat lines.
- **At the end of a tag duel** only two players speak, one each side: the player whose turn it
  is (for their team) and, from the other team, the player on the other side of the screen
  (WindBot's `TagEndSpeaker`).

How it works: WindBot starts a line that may be skipped with character 1, which the game takes
off before showing it.

Code: `Game::ShowTwoBubble` / `DrawTwoBubbles` (two-player and tag), `ShowFourBubble` /
`DrawFourBubbles`, `ShowFiveBubble` / `DrawFiveSpeakers` in `gframe/drawing.cpp`; the chat
lines are routed in `DuelClient` (STOC_CHAT), and the room waits for the last bubbles before it
closes.
