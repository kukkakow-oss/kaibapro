# Hints for the bots

The engine sends the bots (the four-player WindBot) a few extra `MSG_HINT` types. The game client
ignores them, and each host passes them only to the player they're for.

| Hint | Value | Sent | Data |
|---|---|---|---|
| `HINT_BOT_CHAIN` | 20 | to the activating player, just before `MSG_CHAINING` | `BOT_CHAIN_*` flags: a card's activation, from the hand, a Quick Effect, an effect that equips (`CATEGORY_EQUIP`) (for the bots' lines; SPEECH_BUBBLES.md) |
| `HINT_BOT_FUTILE` | 21 | Speed Square: before an idle, battle or chain prompt | the index of a listed effect that only summons and could be activated only because of the full-field rule, with nowhere for what it summons to go (SPEED_SQUARE.md) |
| `HINT_BOT_EQUIP` | 23 | to the activating player, just before `MSG_CHAINED`, for an effect that equips | what its script's `SetOperationInfo` for `CATEGORY_EQUIP` says about the card it equips: `BOT_EQUIP_SELF` (1: it names the card whose effect it is), `BOT_EQUIP_OTHER` (2: a card from the Deck, hand, GY... with none named), `BOT_EQUIP_UNKNOWN` (0: nothing, or cards without this one; scripts name either the card equipped or the monster it goes on, e.g. a Union's target) or `BOT_EQUIP_NONE` (3: it doesn't equip after all: its script dropped `CATEGORY_EQUIP` as it chose targets, e.g. "activate 1 of these effects"). It always follows a `HINT_BOT_CHAIN` with the equip flag. The bots use it for their equip lines (SPEECH_BUBBLES.md) |
| `HINT_BOT_STATS` | 22 | before every idle, battle or chain prompt, once for each listed effect | the effect's index in the list, plus `BOT_STATS_ATK` (0x10000: `CATEGORY_ATKCHANGE`), `BOT_STATS_DEF` (0x20000: `CATEGORY_DEFCHANGE`), `BOT_STATS_OTHER` (0x40000: any other category) and `BOT_STATS_SENT` (0x80000, always set) |

All of them come from `field::sort_select_chains` (`playerop.cpp`) or the chain code, and the hosts
(`single_duel.cpp`, `tag_duel.cpp`, `four_duel.cpp`, `five_duel.cpp`) route them by type.

## What the Smart AI does with `HINT_BOT_STATS`

WindBot's Smart AI (the random decks' AI, `Game/AI/Decks/SmartExecutor.cs`, section "Temporary
changes") uses the categories to spot effects that only change ATK/DEF. When the card's text also
says the change only lasts until the end of the turn, the Battle Phase or the Damage Step, the AI
uses the effect only in these cases:
- **During an attack** that involves the monster it changes: our attacker or defender when it
  raises, theirs when it lowers. It has to make that battle go better for us. For example, a DEF
  boost is used only on our Defense Position monster being attacked, and only when its DEF then
  reaches at least the attacker's ATK.
- **Chained to an effect whose text checks ATK/DEF**, such as "with 1500 or more ATK" or "the
  highest ATK". The change has to move a monster to the helpful side of that check: out of reach of
  the opponent's effect, or into reach of ours. When the effect compares ATK with something the AI
  can't work out, it's allowed.
- **Otherwise (no chain, no attack)**, only on our turn before attacking, and only if this turn's
  battle plan is better with the change: it makes an attack happen, turns a losing fight into a win,
  or adds damage. Never in Main Phase 2 or on the opponent's turn.

The text gives how much the change is ("gains 500 ATK", "becomes 0", "halved"). When it doesn't
("gains ATK equal to..."), the AI assumes 1000.

An effect with **no category at all** that only changes a Level, Type, Attribute or name until the
end of the turn: when chained to something, the AI uses it only if that chain link's text mentions
the same kind of thing. Used on its own (for example, to line up an Xyz or Synchro Summon), it's
left alone.

With an older game that doesn't send `HINT_BOT_STATS`, the AI behaves as before.
