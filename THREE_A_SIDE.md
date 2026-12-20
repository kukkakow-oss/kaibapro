# 3 a side (Bot Theater)

Two teams of three bots on one shared field, six players in all, each with their own Life
Points, hand, Deck and Extra Deck. On the `four-player` branch, with the four-player WindBot.

## The rules

- **Seats.** When the duel starts, the game seats the six players at random (no
  rock-paper-scissors): two teams of three. In each team there's a right, a centre and a left
  player, as the team sees its own side of the field. In a tournament match each team's three
  stay together (the game picks their places at random, and which team goes first).
- **Turns go clockwise:** the first team's right, centre and left players, then the other
  team's right, centre and left players, and round again, skipping anyone who's out. Everybody
  draws on their first turn (including the very first turn of the duel).
- **Zones.** Each team has the usual five Main Monster Zones, five Spell & Trap Zones and a
  Field Zone on its side, and the two Extra Monster Zones are shared out between the teams.
  - The **left** player can use the two leftmost Main Monster Zones, the left Extra Monster
    Zone and the three leftmost Spell & Trap Zones.
  - The **right** player can use the two rightmost Main Monster Zones, the right Extra Monster
    Zone and the three rightmost Spell & Trap Zones.
  - The **centre** player can use the middle three Main Monster Zones and the middle three
    Spell & Trap Zones (neither Extra Monster Zone).
  - Neighbours share the zones where their parts overlap (the second and fourth Main Monster
    Zones, and the middle three Spell & Trap Zones), first come first served. The same holds
    when a card puts something on the other team's side: only in the zones that player could
    use on their own side.
  - The Extra Monster Zone that's the near team's left one is the far team's right one (and
    the other way round), as on a normal field.
- **Shared by each team:** the Field Zone (a Field Spell played by one member replaces a
  teammate's), the Graveyard and the banished cards. A card that says "your Graveyard" or
  "your banished cards" means the whole team's pile.
- **Your cards.** Each player may only activate, attack with, change the position of, or
  tribute the cards they control: the cards they played, or took control of with an effect.
  Everyone can still respond with their own Spells, Traps and monster effects (from the hand
  too) whenever the timing allows, as in four-player duels: a chain goes round all six
  players.
- **Pendulum.** The team's Pendulum Scales are the left player's leftmost Spell & Trap Zone
  and the right player's rightmost one. Any member can Pendulum Summon with both of them; the
  centre player can't place a scale (they have no Pendulum Zone), but can still summon.
- **Life Points** are each player's own. The centre player starts with twice the host's LP
  setting, the side players with the setting.
- **Knocked out.** When a side player is out, every card of theirs leaves the duel: from the
  field (including cards someone else controls), the Field Zone, the Graveyard and the
  banished cards. Their teammates don't get their zones, so a team that has lost a side player
  has lost that player's Extra Monster Zone and Pendulum Scale (and can't Pendulum Summon). A
  team loses when its centre player is out, whether or not side players are left; the last
  team standing wins.
- **A centre player who loses teammates:** with one teammate out, the centre player draws 1
  more card in each of their Draw Phases (2 instead of 1, and 1 more than a card such as
  Time-Tearing Morganite says); with both out, they also get 1 more Normal Summon or Set each
  turn.
- **Attacks.** Nobody attacks until all six players have had a turn (the first attack can come
  on turn 7). A monster may attack any of the other team's monsters, or any player still in on
  the other team whose three Monster Zones (their own part: two Main Monster Zones and an Extra
  Monster Zone for a side player, the middle three for the centre player) hold no monster,
  whoever controls the monsters there. So a monster in the second Main Monster Zone shields
  both the left and the centre player, and one in the left Extra Monster Zone only the left
  player. Effects that let a monster attack directly anyway still do.
- **"Your opponent's" hand, Deck and Extra Deck.** A card or effect that looks at, takes from
  or sends from an opponent's hand, Deck or Extra Deck (discarding, milling, drawing, looking
  at the hand) works on the player straight across the table: right against the other team's
  left, centre against centre, left against right. Other "your opponent" effects pick an
  opponent as in four-player duels.

### Limits worth knowing

- An effect that names a player through the event that set it off (for example "discard from
  the hand of the player who took the damage") keeps that player, not the one across.
- Lasting effects that say "your opponent can't ..." apply to all three opponents.
- Which effects count as touching a hand, Deck or Extra Deck is worked out from what the
  effect does and its categories; a few unusual scripts may still pick another opponent.
- With six players a chain passes through everyone, so duels take longer than four-player ones.

## Playing it

- In the host window, set Duel Mode to **3 a side (6 players)** (`mode = 5` in
  `bot_theater.conf`). Bot Theater asks the bot script for six bots (`--three`).
- `random_duel.py --three --launch` makes six random decks (RandomA to RandomF) and sends in
  six bots. The bots must be the four-player WindBot build.
- **Tournaments:** tick Tournament as usual. Each entrant is a team of three decks and keeps
  its team for every round (`--three` makes the script's tournament a "3 a side" one:
  single elimination or round robin, 2-21 teams). Before each duel the script writes the two
  teams to `bot_theater_match.txt` (`format 5`), and the game seats them together.
- **Let it roll** has 3 a side as its tenth mode (LET_IT_ROLL.md): an 8-team single-elimination
  tournament (24 decks), starting LP 3000 (6000 for the centre players), no starting hand, one
  card a draw.
- The lobby window has four rows; in a 3 a side room they show the six players in groups
  (players 1-2, 3, 4-5 and 6), with each row's tick meaning the whole row is ready.

## What you see

- The field is shown as in five-a-side (FIVE_A_SIDE.md), with three portraits a team instead of
  five: the far team's along the top of the window, the near team's along the bottom, each in
  line with that player's columns. Over each portrait is the player's LP, under it their name.
- **Hands** aren't laid out on the field: each player's hand is a fan of small face-down card
  backs behind their portrait (above it for the near team, below it for the far team), as many
  as the cards in the hand. A card shows on the field while it moves to or from a hand.
- **Player colours**, by where a player sits on the screen (on either team): yellow for the
  player on the left, red for the centre player, blue for the player on the right. The player
  taking the turn has a frame round their portrait and a faint wash over their zones in their
  colour; each hologram's beam, glow and frame are in the colour of the player who controls the
  card (so the colour changes when control does); and the border round the card window at the
  top left is in the colour of the player whose action it shows. After Swap the colours go by the
  new places on the screen. A player who's out is greyed and their fan is gone.
- **Direct attacks:** the attack arrow points at the portrait of the player being attacked.
- **Speech bubbles** as in five-a-side: one speaker place per team, beside the field, and the
  lines follow the tag-duel rules (SPEECH_BUBBLES.md). A side player knocked out mid-duel says
  a defeat line as they go out; when a centre player is knocked out, only the centre player says
  one for the team.
- **Shorter decision delay:** the bots pause half as long before each decision (the bot
  script's `--delay`) in 3 a side rooms, since six players' turns take long enough.
- **Solo/group tournaments** play their group-against-group matches as 3 a side duels
  (FOUR_PLAYER.md, Tournaments).
- The turn counter is where five-a-side's is, left of the far half of the field. The Deck and
  Extra Deck counts shown are the team's (its members' added together).
- Replays: the replay records all six names, decks and starting LP (replay flag `REPLAY_SIX`,
  0x100) and plays back with the same display. The Swap button turns the field round.

## How it's built

- Engine (`bot_theater_core`): six players (`MAX_PLAYERS` 6; `PLAYER_NONE` 8, `PLAYER_SELFDES`
  9, `PLAYER_ALL` 10), set by `set_player_count(duel, 6)`; `DUEL_THREE_A_SIDE` (0x400) from the
  host. Seats 0-2 are one team (right, centre, left), 3-5 the other; `field::three_a_side()`,
  `trio_zones` (each role's zone flags), `trio_scale`, `trio_zones_empty` (direct attacks),
  `trio_opposite` (5 - seat: the player across). The field grid gives each team's cells and the
  shared Extra Monster Zones (`zone_aliases`), and the Field Zone is aliased between teammates.
  Ranges: teammates count each other's Graveyard, banished cards and Field Zone as their own
  (`side_range`, `scope_range`); Graveyard and banished cards count as controlled by every team
  member for `Card.GetControler`/`IsControler` (`pile_controler`). Looking at an opponent's
  hand, Deck or Extra Deck marks the effect (`note_private_access`) and its opponent becomes the
  player across. A team is out when its centre player is (MSG_PLAYER_OUT reason 3 for the
  teammates); `trio_teammates_out` gives a centre player who has lost teammates their extra draw
  (`get_draw_count`) and Normal Summon (`get_summon_count_limit`). The option strings for picking a player are 1700-1705 (attack directly) and
  1706-1711 (choose an opponent). Players up to 4 are written to the client as before; six-player
  messages carry the engine's numbers.
- Host (`gframe/four_duel.cpp` with six seats, `MODE_THREE` = 5): seating (tournament teams by
  name), centre players' double LP, MSG_START of `START_MSG_SIZE6` bytes, replays with
  `REPLAY_SIX` (six names, decks by seat, then six int32 starting LPs after the duel options).
  No time limit.
- Display: `DuelInfo::isSix`, `LocalPlayer` (seats turned so the viewer's team is at the bottom),
  `ClientField::Side`/`SideM`/`SideS`/`SideCount` (a team's cells and piles), `DrawSixPortraits`,
  `SixPortraitRect`, `DrawSixTurnCounter`, `BoardPointUnder` (aiming the direct-attack arrow).
- WindBot: `Duel.IsThreeASide`, `SeatCount` 6, the team's two Pendulum Scales, direct attacks
  only on an opponent whose three Monster Zones are empty (`ThreeZonesEmpty`), a knock-out
  direct attack made by its weakest monster that still knocks out (`GameAI.WeakestFinisher`), the six-player
  option strings, the tag rules for its lines.
- Tested with `tools/duel_harness` (six-deck lines: every turn, attack, direct attack, card
  placement and Tribute checked against these rules, `THREEBUG:...` on a failure; 600 duels at
  3000 LP with no starting hand and 300 at 8000 LP with five cards, all finished, no rule
  failures or script errors), the two-player, free-for-all, team, Speed Square, Vaylantz and
  five-a-side regression sets (unchanged), rooms of six network bots in the game's host, a
  3 a side tournament match run by the bot script, and replays.
