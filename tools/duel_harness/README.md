# Duel harness (engine test bed)

Plays thousands of duels between random players on Linux, with no graphics or network, to find
engine crashes, freezes and script errors. Each duel runs in its own process, so a crash or a
freeze (60 seconds by default) is reported instead of stopping the run.

The players choose at random among the legal options the engine offers, with a few limits so
duels end (at most 40 actions a turn, 12 attacks, 60 turns per duel).

## Files

- `harness.cpp`: the program. It links against the engine (kaibapro-core with `bot_theater_core`
  copied over it) and Lua 5.4 compiled as C++.
- `gen_decks.py`: writes random decks with `random_duel.py`'s own deck builder.
- `gen_normal_decks.py`: writes random decks of Normal Monsters only (four per duel by default),
  for testing four-player duels before card effects come in.
- `summary.py`: totals the results and groups the script errors.
- `luacheck.cpp`: checks Lua files for syntax errors.
- `geomtest.cpp` (`make ... geomtest`): checks the four-player field grid (shared zones, Link
  Arrows and columns across fields) on a hand-built position; prints PASS.

## Building (Linux)

With the Makefile: `make CORE=path/to/engine LUA=path/to/lua/src OUT=build`.
By hand:

```
# engine: kaibapro-core at the pinned commit, with bot_theater_core/* copied over it, in $CORE
# Lua 5.4 sources in $LUA
for f in $LUA/*.c; do case $f in */lua.c|*/luac.c|*/onelua.c|*/linit.c) continue;; esac
  g++ -x c++ -O2 -DLUA_USE_LINUX -w -c $f -o obj/$(basename $f .c).o; done
for f in $CORE/*.cpp; do g++ -std=c++14 -O2 -DLUA_USE_LINUX -w -I$LUA -c $f -o obj/$(basename $f .cpp).o; done
ar rcs libcore.a obj/*.o
g++ -std=c++17 -O2 -w -I$CORE -I$LUA harness.cpp -o harness libcore.a -lsqlite3
```

## Running

```
python3 gen_decks.py FOLDER_WITH_random_duel.py cards.cdb script decks.txt 20000 SEED 2
mkdir -p run/res && cd run && ln -s /path/to/script script
../harness /path/to/cards.cdb ../decks.txt 0 20000 2 > ../out.txt
python3 ../summary.py ../out.txt
```

Arguments: `harness CARDS_CDB DECK_FILE [first] [count] [jobs] [-v] [-t SECONDS] [-turns N] [-replay DIR] [-lp N] [-hand N] [-draw N]`.
`-lp`, `-hand` and `-draw` set the starting LP, the starting hand and the cards a draw (default
8000, 5 and 1).
`-v` prints every message and answer for one duel, to replay a problem duel by its number
(add the environment variable `HARNESS_HEX=1` to print the raw messages too).
`-replay DIR` also saves each duel as `DIR/duel_NUMBER.yrp`, a replay the game can play (put it
in the game's `replay` folder). Recording uses a different random seed for the engine, so a
recorded duel doesn't play out the same as the unrecorded one with the same number; it does play
out the same every time it is recorded.

A deck line with four decks is played as a four-player duel (the engine on the `four-player`
branch): `python3 gen_normal_decks.py cards.cdb decks4.txt 2000 SEED 4`. In four-player
results the winner is 0-3 (4 for a draw) and the note lists the players in the order they
were eliminated, such as `out:203`.

`-teams FORMAT` (`ffa`, `2v2`, `1v1v2`, `1v3` or `random`) plays four-player duels as team
matches, with teams, colours and starting LP picked as the game's host does. The note then
adds `teams:` (each seat's team) and `fN` (the format), and `TEAMBUG:...` if a direct attack or
an attack-target choice was aimed at a teammate, a teammate was offered as the opponent, or a
duel ended with opponents of the winner still in.

`-speed` plays four-player duels on the Speed Square field (SPEED_SQUARE.md). The note then
adds `ss aN fN tN` (attacks declared, field states and other players' monsters offered as
Tributes checked) and `SSBUG:...` if a card was in a Monster Zone 0 or 4, a card other than a
Pendulum Scale was in a Pendulum Zone, two cards were in one square, an attack was declared from a
zone that may not attack that player or monster, or someone else's monster outside the player's
Main Monster Zones was offered as a Tribute (Soul Exchange and Ra - Sphere Mode in the hand excepted).

A deck line with ten decks is played as a five-a-side duel (two teams of five, one column
each; see FIVE_A_SIDE.md): decks 1-5 are team 0's members in turn order, decks 6-10 team 1's.
The note adds `five aN pN`, the number of attack-target choices and card placements that were
checked, and `FIVEBUG:...` if the turns went out of order (`turn-order`), someone attacked
before all ten had had a turn (`early-attack`), an attack target outside the attacker's column
was offered (`attack-column`), or a card was placed outside the playing members' columns
(`monster-column`, `spell-column`). Make ten-deck lines by joining five two-deck lines:
`paste -d'|' - - - - - < decks.txt > decks10.txt` (recording isn't supported for these yet).

A deck line with six decks is played as a 3 a side duel (two teams of three; see
THREE_A_SIDE.md): decks 1-3 are the first team's right, centre and left players, decks 4-6 the
other team's. The note adds `three aN dN fN tN xA/P pR/C/L`: attacks checked, direct attacks,
field states checked, Tribute choices checked, chain links that looked at an opponent's hand,
Deck or Extra Deck aimed at the player across (A) out of all such links (P), and Pendulum
Summons by right, centre and left players, then `drA/B cC/D nE/F/G`: Draw Phase draws of the
expected size and not (B: cards that change the draw), the same for centre players with a
teammate out (who draw 1 more), and turns with 2 or more Normal Summons/Sets by a centre player
with both teammates out (E) out of all their turns (F), and by anyone else (G: cards that allow
more). `THREEBUG:...` names a rule broken: `turn-order`,
`early-attack` (before all six have had a turn), `attacker-not-turn-player`, `direct-not-open`
or `direct-choice-not-open` (a direct attack on a player with a monster in one of their three
Monster Zones), `monster-zone-missing` / `szone-missing` (a card in a zone its controller doesn't
have, or two cards in one place), `tribute-teammate` / `tribute-opponent`, `opponent-choice` /
`four-player-option` (a wrong player offered), `centre-out` / `team-out-with-centre-in` (a team
not out with its centre player, or out without), `win`. Make six-deck lines by joining three
two-deck lines: `paste -d'|' - - - < decks.txt > decks6.txt`. With `HARNESS_ACROSS=1` each link
not aimed across is printed (`NOTACROSS`).

Every duel also checks the engine's `HINT_BOT_STATS` hints (BOT_HINTS.md): before each battle and
chain prompt there must be one for each listed effect, in order. A duel where they don't line up
gets `STATSBUG` and the number of such prompts in its note. Likewise each activation flagged as
equipping (`BOT_CHAIN_EQUIP`) must get one `HINT_BOT_EQUIP` before `MSG_CHAINED`, and no other
activation one (`EQUIPBUG`). With `HARNESS_STATS=1` the note also counts the effects offered
that only change ATK/DEF (`stats-onlyN`) and the equip hints by answer (`equipU/S/O/N`: unknown,
the card itself, another card, not equipping after all); `HARNESS_EQUIPLOG=1` prints each (`EQUIPHINT code answer`).
A network bot (`-net`) with `HARNESS_EQUIPLOG=1` prints the equip hints the host passes it
(`NETHINT name type data`: `HINT_BOT_CHAIN` with the equip flag, and `HINT_BOT_EQUIP`); with
`HARNESS_EQUIPLOG=2` also each chain link (`NETCHAIN name chaining code` / `chained n`).

Each duel runs in a fresh process with address randomisation turned off, so it plays out the same
way every time. Each result line is
`R duel seed outcome winner reason turns answers retries fingerprint note`, where the fingerprint
covers every message the engine sent and every answer given, and outcome
is 0 finished, 1 turn limit, 2 answer limit, 3 stuck (the engine refused every answer),
4 unreadable message; a crash or freeze shows as `R duel - CRASH` or `HANG`. Lines starting
`E ` are script errors from that duel, `D ` debug messages.

## Network bot (testing the game's host)

`-net` plays one duel in a room hosted by the game (single duel, tag, free-for-all, five-a-side
or 3 a side) as a bot
that answers at random, the same way as above, so the host's side of the game can be tested
without WindBot:

```
harness CARDS_CDB DECK_FILE -net HOST PORT NAME LINE INDEX [-seed N] [-save FILE] [-t SECONDS] [-v]
```

It joins the room at `HOST:PORT` as `NAME`, sends deck `INDEX` (counting from 0) of line `LINE` of
`DECK_FILE`, gets ready, and plays until the duel ends (rock-paper-scissors and going first
are chosen at random). `-save FILE` keeps the replay the host sends at the end. It prints one
line at the end:

```
NETBOT name seat turns answers retries winner outcome
```

where seat is the seat the host gave it (free-for-all), winner is the host's MSG_WIN player, and
outcome is 0 finished, 1 the host refused (an error message), 2 connection lost, 3 stuck (the
host refused every answer). Someone has to host the room and start the duel: on Linux, the game
with Bot Theater enabled, `skip_host_window = 1` and the wanted `mode` in `bot_theater.conf`
hosts straight away, watches as a spectator and starts the duel once every seat is ready.
