# Speed Square (Bot Theater, four players)

A four-player free-for-all on a 7x7 field. Choose **4-player: Speed Square** in the host
window's Duel Mode list (`ffa_format = speed_square` in `bot_theater.conf`), or let **Let it
roll** pick it (its ninth mode). Starting LP, hand and draw are whatever the room uses (Let it
roll: the same as its free-for-all, 6000 LP, no starting hand, 1 card a draw), and its
tournaments are free-for-all ones (four decks a duel, the winners go through; Let it roll: 16
decks). It isn't one of the formats "4-player: random" picks from.

## Field

The whole field, from the bottom player (A = portrait, no centre square):

```
   A    B    GY   F    MD   ED   A
   ED   P    S    S    S    P    B
   MD   S    M    E    M    S    GY
   F    S    E    .    E    S    F
   GY   S    M    E    M    S    MD
   B    P    S    S    S    P    ED
   A    ED   MD   F    GY   B    A
```

One player's part, from their own side (their zone numbers in brackets):

```
        E(5)     E(6)
   M(1) M(2)     M(3)              Main Monster Zones (1-3), Extra Monster Zones (5, 6)
P(0) S(1) S(2) S(3) P(4)           Pendulum Zones (Spell & Trap Zones 0 and 4), Spell & Trap Zones 1-3
A ED  MD   F   GY   B              portrait, Extra Deck, Deck, Field Zone, GY, banished
```

- **Monster Zones** (the inner ring of eight squares). Each player has three Main Monster Zones
  and two Extra Monster Zones. A corner is a Main Monster Zone of both players beside it. A
  player's centre zone is also the right Extra Monster Zone of the player on their left and the
  left Extra Monster Zone of the player on their right. Every square is first come, first served,
  and the usual four-player rules apply: whoever puts a monster there controls it, and only they can
  declare attacks with it or activate its effects. A player can Tribute (or use as material) the
  monsters in their own Main Monster Zones, whoever controls them, and their own monsters in their
  Extra Monster Zones, but not someone else's monster that's in one of their Extra Monster Zones
  (that square is the other player's centre zone), unless a card says otherwise (Soul Exchange,
  The Winged Dragon of Ra - Sphere Mode). The Extra Monster Zone rules are as usual
  (an Extra Deck monster goes to an Extra Monster Zone or a zone a Link Monster points to).
- **Link Arrows and columns** follow the grid, turned for each player; a column runs right
  across the field (so the left and right columns take in the neighbour's Monster Zones on that
  side).
- **Spell & Trap Zones** (the middle ring): three each. **Pendulum Zones** are its corners, each
  shared by the two players beside it, for Pendulum Scales only. Either of them may put a scale
  there, and it counts for both: a player may Pendulum Summon with their own scales, a neighbour's,
  or one of each. A Pendulum Zone is in no Monster Zone's column, but while a card there has one of
  its own effects activated or resolved, it counts as being in its controller's nearer side column
  (the left Pendulum Zone in the column of Main Monster Zone 1, the right one in that of Main
  Monster Zone 3), for its sequence (`Card.GetSequence()` gives 1 or 3) and its column. So a
  Vaylantz card can Special Summon itself to that corner; if the corner is taken, the full-field
  rule sends it to the GY (a Pendulum Monster from the field: face-up to the Extra Deck). "Your Pendulum Zone" means the two corners beside you, whoever put the cards
  there; "your opponent's Pendulum Zone" means the two you don't share. A card leaving a Pendulum
  Zone goes to its owner's GY, Extra Deck and so on, as usual.
- **Outer ring**: Extra Deck, Deck, Field Zone, GY and banished cards, which are in no column;
  the portraits sit in the corners.

## Attacks

A monster's zone decides who it may attack:

- left Main Monster Zone (1): only the player on the left (the next player);
- centre (2): only the player across;
- right (3): only the player on the right (the player before);
- an Extra Monster Zone: any opponent.

It may attack any of that player's monsters, wherever they are, or the player directly when
they control no monsters. A player who is out still has their side of the field, so a monster
in a zone facing them can't attack (it can still be moved, Tributed and so on).

## Full field

When a card's effect would put a card on the field but every zone it could use is taken, the
effect can still be activated and resolved: the card goes to the GY instead (a Token just isn't
created, so Scapegoat with three free zones makes three). Card scripts count zones as if the
player had the usual five Main Monster Zones and five Spell & Trap Zones (with the same squares
taken), which lets these effects be activated; then the engine's own no-zone rule sends the card
that finds no zone to the GY. This is only for cards' effects, not for summoning procedures
(Normal, Pendulum, Synchro, Link Summons and so on), activating a Spell or Trap Card, or
continuous effects.

## Display

- The square fills the height of the window, so the field is drawn bigger than the free-for-all
  cross (about an eighth bigger in a 1920x1040 window); the name boxes, speech bubbles and numbers
  keep their usual size on screen.
- The top and bottom players' hands lie across the outer edge of the square, over the edge of
  their outer row; the side players' hands just outside the square.
- Holograms fill their zones as in a free-for-all, with no movement, but each is turned so its
  bottom faces its controller's edge of the field.
- Pendulum Zones are amber; Field Zone, GY and banished keep their free-for-all colours.
- Voice lines are the free-for-all ones (`Dialogs/4ffa.json`).

## Bots (WindBot)

WindBot reads the Speed Square byte at the end of the four-player start message and then:

- plans attacks by the attacker's zone (each attacker only against the monsters of a player it
  may attack, and directly when that player has nothing left);
- when an Extra Monster Zone monster is about to attack a player directly and a Main Monster Zone
  monster facing that player could too, with ATK at least their LP, attacks with the Main
  Monster Zone monster instead (the weakest, if there are several), keeping the Extra Monster
  Zone one, which may attack anyone, for the others; a direct attack from a Main Monster Zone
  names the player it faces in the bot's line;
- in its "defend if only Defense Position survives the opponent's next turn" rule, only weighs
  opposing monsters whose zones face it (including those in Extra Monster Zones, which may
  attack anyone);
- picks a Monster Zone by what the monster could attack from there: an Extra Monster Zone first,
  then the zone facing a player with no monsters, then one facing a monster it beats (fewer LP
  first), never one facing a player who is out if there's another; a corner before the centre;
- counts a neighbour's Pendulum Scale in a shared corner as its own (scale placement, Pendulum
  Summons);
- never activates an effect that only summons when everything it would summon would go to the GY
  under the full-field rule. The engine works this out (the effect's categories say it only
  summons, its activation check passed only because the full-field rule raised a zone count from
  0, and it would fail with the zones counted as they are) and tells the bot just before the idle,
  battle or chain prompt (`HINT_BOT_FUTILE`, the host passes it to that player only).

Including Extra Monster Zone monsters in these checks costs nothing noticeable: the attack plan
only gets fewer attacker-target pairs to try than in a free-for-all, never more.

## How it's built

- Engine (`bot_theater_core`): `DUEL_SPEED_SQUARE` (0x200) with four players. `field::grid_point`
  and `grid_zones_at` place the zones; `zone_aliases` lists the other names of a square;
  `shared_blocked`, `is_location_useable`, `is_place_useable` and `material_mzone` handle the
  shared squares; `speed_square_attack_players` and `get_attack_target` the attacks;
  `pzone_card_in_range`, `in_own_pzone` and the injected `Auxiliary.PendCondition` the shared
  Pendulum Zones (with `core.proc_user` while a player checks a Pendulum Summon on a neighbour's
  scale); `full_field_relief` / `full_field_count` the full-field rule. `Duel.IsSpeedSquare()`
  for scripts.
- Game: `FourDuel::speed_square` (the host), `DuelInfo::speedSquare`, `ClientField::Square()`,
  `FourZonePoint`, `FourZoneAt`, `four_ui_scale` and the `square_zones` list in `drawing.cpp`.
- Tests: `tools/duel_harness` with `-speed` (rule checks tagged `SSBUG:`), and the Speed Square
  cases in `geomtest`.
