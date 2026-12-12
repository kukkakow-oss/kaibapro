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
- **3 a side:** as five-a-side, one place per team (THREE_A_SIDE.md); the lines follow the tag
  rules below.

**What the bots say.** A summon line whenever they summon a monster, an attack line whenever
they declare an attack ("welcome" for a direct attack, "attack" for an attack on a monster),
"newturn" and "endturn" lines as their turn starts and ends, a line for most cards and effects
they activate (below), and at the end of the duel a defeat line ("ondirectattack") and a
victory line ("directattack"). All but the last two are only shown if their speaker place is
free: if a line is still showing there (or waiting), or the last one went less than a second
ago, they're skipped (and a bot says a
"newturn" line only half the time, on a coin toss). Defeat and victory lines are never
skipped: they wait a moment for the line showing. Where a list has several lines, one is
picked at random.

- **Turn lines:** the player whose turn it is says a "newturn" line as it starts (not on the
  duel's first turn) and an "endturn" line as they go to the End Phase (so it shows before the
  next player's turn starts). In tag duels the partners hand over to each other instead: when a
  team's first player ends their turn they say an "endturn" line, and when its second player
  starts theirs they say a "newturn" line. With clockwise turns each team plays twice in a row
  after the first turn, so the first player is whoever plays the first of the two (the duel's
  opening turn is played alone and gets neither line); in the usual order it's whoever played
  the team's first turn (the bots work out the order at turn 2, so the duel's opening turn gets
  no line here either).
- **Activation lines** (the lists are in WindBot, and a list of the same name in
  `Dialogs/4ffa.json` replaces one; an empty list turns it off). A card's name is said in
  lower case, or in sentence case (only its first letter a capital), as below.
  - "fieldspell", when a Field Spell is activated: "Welcome to {0}!", {0} being "the" and its
    name in lower case.
  - "equipspell", when an Equip Spell is activated from the hand: "Take {1}, {0}!", {0} being
    the monster it targets and {1} "the" and its name in lower case.
  - "spelltrap", for a Normal or Continuous Spell from the hand, a Quick-Play Spell or a
    Normal or Continuous Trap that isn't answering an opponent, or a Pendulum Scale: "{0}!"
    (sentence case).
  - "response", for a Quick-Play Spell or a Normal or Continuous Trap answering an opponent's
    activation (the chain link before it is theirs), summon or attack (with no chain, just
    after it): "Not so fast!  {0}!" or "Too slow!  {0}!" (sentence case).
  - "ritualspell", for a Ritual Spell, said only half the time (a coin toss): "I fulfill the
    {0}!", {0} its name in lower case.
  - "countertrap", for a Counter Trap: eight lines, {0} its name in lower case, {1} in
    sentence case.
  - "monstereffect" and "quickeffect", for a monster's effect that isn't a Quick Effect, or
    is: four lines each, {0} the monster.
  - **`Dialogs/exceptions.txt`** (WindBot) lists the Field and Equip Spells said differently:
    a name on its own is said without "the" (a Field Spell's as written on the card, an Equip
    Spell's in sentence case); with "*" before it, the line is only "{name}!" (sentence case);
    with "/" before it and a line in quotes after it, an Equip Spell says that line ({0}: the
    monster it targets).
  - Nothing is said for a Spell or Trap's effects once it's face-up, a Pendulum effect, or a
    Normal, Continuous or Equip Spell activated after being Set. The game tells the activating bot what kind of activation it is (whether a
    card is being activated, from the hand, and whether it's a Quick Effect: `HINT_BOT_CHAIN`
    in the rules engine, sent to that player only).
- **Short monster names:** in "attack", "directattack", "monstereffect" and "quickeffect" lines,
  {0} (the monster) is its name only up to the first comma ("Albaz, attack!" for "Albaz, the
  Ashened"), or with no comma, up to "the" when that's the first word starting with a small
  letter ("Maestroke" for "Maestroke the Symphony Djinn"; "Keeper of the Shrine" stays whole).
  A few names that would read oddly cut short stay whole (WindBot's `KeepWholeName`: Beyond the
  Pendulum, Exceed the Pendulum, Confronting the "C", the three "... From the Underworld"
  monsters, Soaring Eagle Above the Searing Land, The Shadow Who Controls the Dark).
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
- **3 a side** uses the tag rules: the turn lines are handed over between teammates (a player
  who passes the turn to a teammate says an "endturn" line, one who takes it over from a
  teammate a "newturn" line); {3} is a teammate (the centre player's is their team's right
  player, a side player's the centre player); the opponent a line names is the player straight
  across. A side player knocked out while their centre player is still in says a defeat line
  ("ondirectattack") as they go out. When a centre player is knocked out their team has lost:
  the centre player says a defeat line, and the teammates who go out with them say nothing (a
  centre player still in when the duel is won some other way says it then). At the end one winner
  says a victory line: the player whose turn it is if they're on the winning team, else the
  winner straight across from them, else (if that player is out) the winning team's centre
  player.

If `Dialogs/4ffa.json` has a mistake (a missing comma, or a `"` inside a line: write it as `\"`
or use `'`), the bots still follow these rules but use the standard WindBot lines, and each
bot's log (in the WindBot folder, named after its deck) says which line of the file the mistake
is on.

How it works: WindBot starts a line that may be skipped with character 1, which the game takes
off before showing it.

Code: `Game::ShowTwoBubble` / `DrawTwoBubbles` (two-player and tag), `ShowFourBubble` /
`DrawFourBubbles`, `ShowFiveBubble` / `DrawFiveSpeakers` in `gframe/drawing.cpp`; the chat
lines are routed in `DuelClient` (STOC_CHAT), and the room waits for the last bubbles before it
closes.
