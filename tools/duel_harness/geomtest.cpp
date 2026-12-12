// Checks the four-player field grid (shared zones, Link Arrows and columns across fields).
// Build: make OUT=... geomtest; run: geomtest cards.cdb (prints PASS or the failed checks).
// (The card reader below is the same as in harness.cpp.)

#include "ocgapi.h"
#include "card_data.h"
#include "common.h"

#include <sqlite3.h>
#include <unistd.h>
#include <signal.h>

#include <algorithm>
#include <cstdarg>
#include <functional>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <stack>
#include <string>
#include <unordered_map>
#include <vector>

// ---------------------------------------------------------------- cards

static std::unordered_map<uint32_t, card_data> g_cards;
static std::vector<uint32_t> g_codes;

static uint32_t harness_card_reader(uint32_t code, card_data* data) {
	auto it = g_cards.find(code);
	if (it == g_cards.end()) {
		data->clear();
		return 0;
	}
	*data = it->second;
	return 0;
}

static bool load_cards(const char* path) {
	sqlite3* db = nullptr;
	if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK)
		return false;
	sqlite3_stmt* st = nullptr;
	const char* sql = "select id, alias, setcode, type, atk, def, level, race, attribute from datas";
	if (sqlite3_prepare_v2(db, sql, -1, &st, nullptr) != SQLITE_OK) {
		sqlite3_close(db);
		return false;
	}
	while (sqlite3_step(st) == SQLITE_ROW) {
		card_data cd;
		cd.code = sqlite3_column_int(st, 0);
		cd.alias = sqlite3_column_int(st, 1);
		if (sqlite3_column_type(st, 2) == SQLITE_BLOB) {
			auto blob = static_cast<const unsigned char*>(sqlite3_column_blob(st, 2));
			int bytes = sqlite3_column_bytes(st, 2);
			int count = 0;
			for (int i = 0; blob && i + 1 < bytes && count < SIZE_SETCODE; i += 2) {
				uint16_t c = (uint16_t)(blob[i] | (blob[i + 1] << 8));
				if (c)
					cd.setcode[count++] = c;
			}
		} else {
			uint64_t sc = (uint64_t)sqlite3_column_int64(st, 2);
			if (sc)
				cd.set_setcode(sc);
		}
		cd.type = (uint32_t)sqlite3_column_int64(st, 3);
		cd.attack = sqlite3_column_int(st, 4);
		cd.defense = sqlite3_column_int(st, 5);
		if (cd.type & TYPE_LINK) {
			cd.link_marker = cd.defense;
			cd.defense = 0;
		}
		uint32_t level = (uint32_t)sqlite3_column_int(st, 6);
		cd.level = level & 0xff;
		cd.lscale = (level >> 24) & 0xff;
		cd.rscale = (level >> 16) & 0xff;
		cd.race = (uint32_t)sqlite3_column_int64(st, 7);
		cd.attribute = (uint32_t)sqlite3_column_int64(st, 8);
		g_cards[cd.code] = cd;
		g_codes.push_back(cd.code);
	}
	sqlite3_finalize(st);
	sqlite3_close(db);
	std::sort(g_codes.begin(), g_codes.end());
	return true;
}
#include "duel.h"
#include "field.h"
#include "card.h"
static byte* no_script(const char*, int* len) { *len = 0; return nullptr; }
static uint32_t no_message(intptr_t, uint32_t) { return 0; }
static int failures = 0;
static void check(bool ok, const char* what) {
	if (!ok) {
		printf("FAIL %s\n", what);
		++failures;
	}
}
int main(int argc, char** argv) {
	if (argc < 2 || !load_cards(argv[1])) {
		printf("usage: geomtest cards.cdb\n");
		return 2;
	}
	set_card_reader(harness_card_reader);
	set_script_reader(no_script);
	set_message_handler(no_message);
	intptr_t pd = create_duel(1);
	set_player_count(pd, 4);
	for (int p = 0; p < 4; ++p)
		set_player_info(pd, p, 8000, 0, 1);
	field* f = ((duel*)pd)->game_field;
	f->core.duel_rule = 5;
	// Link Arrow TOP from player 0's left corner (zone 0) points at player 1's zone 3.
	new_card(pd, 1482001, 0, 0, LOCATION_MZONE, 0, POS_FACEUP_ATTACK);	// Clara & Rushka (TOP)
	new_card(pd, 32864, 1, 1, LOCATION_MZONE, 3, POS_FACEUP_ATTACK);
	// LEFT and RIGHT from player 2's middle zone: player 2's zones 1 and 3.
	new_card(pd, 5329790, 2, 2, LOCATION_MZONE, 2, POS_FACEUP_ATTACK);	// Protocol Gardna (LEFT, RIGHT)
	new_card(pd, 32864, 2, 2, LOCATION_MZONE, 1, POS_FACEUP_ATTACK);
	// BOTTOM from player 3's right Extra Monster Zone (6): player 3's zone 3.
	new_card(pd, 1948619, 3, 3, LOCATION_MZONE, 6, POS_FACEUP_ATTACK);	// Xtra HERO Wonder Driver (BOTTOM, TOP)
	new_card(pd, 549481, 3, 3, LOCATION_MZONE, 3, POS_FACEUP_ATTACK);
	card* corner = f->player[0].list_mzone[0];
	card_set s;
	corner->get_linked_cards(&s);
	check(s.size() == 1 && s.count(f->player[1].list_mzone[3]), "corner TOP arrow reaches the left neighbour's zone 3");
	check(f->get_linked_zone(1) == 0x8, "player 1's zone 3 counts as linked");
	s.clear();
	f->player[2].list_mzone[2]->get_linked_cards(&s);
	check(s.size() == 1 && f->player[2].list_mzone[2]->get_linked_zone() == 0xa, "LEFT/RIGHT arrows stay in the row");
	s.clear();
	f->player[3].list_mzone[6]->get_linked_cards(&s);
	check(s.size() == 1 && s.count(f->player[3].list_mzone[3]), "Extra Monster Zone BOTTOM arrow");
	s.clear();
	corner->get_column_cards(&s);
	check(s.size() == 1 && s.count(f->player[1].list_mzone[3]) && !corner->is_all_column(), "a corner's column runs along the neighbour's row");
	check(!f->is_location_useable(1, LOCATION_MZONE, 4), "a used corner is used for both neighbours");
	check(f->is_location_useable(1, LOCATION_MZONE, 0), "the other corner is free");
	check(!f->is_location_useable(2, LOCATION_MZONE, 5), "a used Extra Monster Zone is used for both neighbours");
	end_duel(pd);

	// Speed Square: 3 Main Monster Zones (1-3) on the inner ring, Extra Monster Zones (5, 6) at its
	// sides, Pendulum Zones (Spell & Trap Zones 0 and 4) in the corners of the middle ring.
	pd = create_duel(2);
	set_player_count(pd, 4);
	for (int p = 0; p < 4; ++p)
		set_player_info(pd, p, 8000, 0, 1);
	f = ((duel*)pd)->game_field;
	f->core.duel_rule = 5;
	f->core.duel_options |= DUEL_SPEED_SQUARE;
	check(!f->is_location_useable(0, LOCATION_MZONE, 0) && !f->is_location_useable(0, LOCATION_MZONE, 4), "ss: no Monster Zones 0 and 4");
	check(!f->is_location_useable(0, LOCATION_SZONE, 0) && !f->is_location_useable(0, LOCATION_SZONE, 4), "ss: Spell & Trap Zones 0 and 4 are Pendulum Zones only");
	// LEFT and RIGHT from player 0's centre zone: its two corners, one of them filled by player 1 (its zone 3).
	new_card(pd, 5329790, 0, 0, LOCATION_MZONE, 2, POS_FACEUP_ATTACK);	// Protocol Gardna (LEFT, RIGHT)
	new_card(pd, 32864, 1, 1, LOCATION_MZONE, 3, POS_FACEUP_ATTACK);
	card* centre = f->player[0].list_mzone[2];
	card* left_corner = f->player[1].list_mzone[3];
	check(centre && left_corner, "ss: cards placed");
	check(!f->is_location_useable(0, LOCATION_MZONE, 1), "ss: player 0's left corner is player 1's zone 3");
	check(!f->is_location_useable(1, LOCATION_MZONE, 6) && !f->is_location_useable(3, LOCATION_MZONE, 5), "ss: player 0's centre is player 1's zone 6 and player 3's zone 5");
	s.clear();
	if (centre) centre->get_linked_cards(&s);
	check(s.size() == 1 && s.count(left_corner), "ss: LEFT/RIGHT arrows reach the corners");
	// BOTTOM and TOP from player 0's left Extra Monster Zone: the left corners of players 0 and 2.
	new_card(pd, 1948619, 0, 0, LOCATION_MZONE, 5, POS_FACEUP_ATTACK);	// Xtra HERO Wonder Driver (BOTTOM, TOP)
	new_card(pd, 549481, 2, 2, LOCATION_MZONE, 3, POS_FACEUP_ATTACK);
	card* emz = f->player[0].list_mzone[5];
	s.clear();
	if (emz) emz->get_linked_cards(&s);
	check(emz && s.size() == 2 && s.count(left_corner) && s.count(f->player[2].list_mzone[3]), "ss: Extra Monster Zone arrows reach both corners");
	check(!f->is_location_useable(1, LOCATION_MZONE, 2), "ss: player 0's left Extra Monster Zone is player 1's centre");
	// columns: player 0's centre zone's column runs to player 2's centre zone
	new_card(pd, 32864, 2, 2, LOCATION_MZONE, 2, POS_FACEUP_ATTACK);
	s.clear();
	if (centre) centre->get_column_cards(&s);
	check(s.count(f->player[2].list_mzone[2]) == 1 && !s.count(left_corner), "ss: the centre column runs across the field");
	// a Pendulum Scale in player 0's left Pendulum Zone is in player 1's right one
	card* scale = ((duel*)pd)->new_card(14105623);	// Odd-Eyes Arc Pendulum Dragon
	scale->owner = 0;
	f->add_card(0, scale, LOCATION_SZONE, 0, TRUE);
	check(scale->current.location == LOCATION_SZONE && scale->current.pzone, "ss: a Pendulum Scale goes in a Pendulum Zone");
	check(!f->is_location_useable(1, LOCATION_PZONE, 1), "ss: the shared Pendulum Zone is used for both neighbours");
	check(f->in_own_pzone(scale, 1) && !f->in_own_pzone(scale, 2), "ss: the scale is in player 1's Pendulum Zone, not player 2's");
	check(f->get_field_card(1, LOCATION_PZONE, 1) == scale, "ss: player 1 sees the scale as its right Pendulum Scale");
	end_duel(pd);

	// Three-a-side: six players on one two-player field. Seats 0-2 are the near team's right,
	// centre and left players, 3-5 the far team's.
	pd = create_duel(3);
	set_player_count(pd, 6);
	for (int p = 0; p < 6; ++p) {
		set_player_team(pd, p, p / 3);
		set_player_info(pd, p, 8000, 0, 1);
	}
	f = ((duel*)pd)->game_field;
	f->core.duel_rule = 5;
	f->core.duel_options |= DUEL_THREE_A_SIDE;
	auto has = [&](int p, uint32_t loc, std::initializer_list<int> yes, std::initializer_list<int> no) {
		for (int s : yes) if (!f->is_location_useable((uint8_t)p, loc, (uint8_t)s)) return false;
		for (int s : no) if (f->is_location_useable((uint8_t)p, loc, (uint8_t)s)) return false;
		return true;
	};
	check(has(0, LOCATION_MZONE, { 3, 4, 6 }, { 0, 1, 2, 5 }) && has(0, LOCATION_SZONE, { 2, 3, 4 }, { 0, 1 }), "3: the right player's zones");
	check(has(1, LOCATION_MZONE, { 1, 2, 3 }, { 0, 4, 5, 6 }) && has(1, LOCATION_SZONE, { 1, 2, 3 }, { 0, 4 }), "3: the centre player's zones");
	check(has(5, LOCATION_MZONE, { 0, 1, 5 }, { 2, 3, 4, 6 }) && has(5, LOCATION_SZONE, { 0, 1, 2 }, { 3, 4 }), "3: the left player's zones");
	check(has(2, LOCATION_PZONE, { 0 }, { 1 }) && has(0, LOCATION_PZONE, { 1 }, { 0 }) && has(1, LOCATION_PZONE, {}, { 0, 1 }), "3: Pendulum Zones: left player's left, right player's right");
	// zone 1 is the near left and centre players'; the near left's Extra Monster Zone is the far right's
	new_card(pd, 32864, 1, 1, LOCATION_MZONE, 1, POS_FACEUP_ATTACK);
	check(!f->is_location_useable(2, LOCATION_MZONE, 1) && f->is_location_useable(0, LOCATION_MZONE, 3), "3: zone 1 is shared by the left and centre players");
	new_card(pd, 1948619, 2, 2, LOCATION_MZONE, 5, POS_FACEUP_ATTACK);	// Xtra HERO Wonder Driver (BOTTOM, TOP)
	check(!f->is_location_useable(3, LOCATION_MZONE, 6) && f->is_location_useable(5, LOCATION_MZONE, 5), "3: the near left's Extra Monster Zone is the far right's");
	new_card(pd, 549481, 4, 4, LOCATION_MZONE, 3, POS_FACEUP_ATTACK);
	card* wd = f->player[2].list_mzone[5];
	s.clear();
	if (wd) wd->get_linked_cards(&s);
	check(wd && s.size() == 2 && s.count(f->player[1].list_mzone[1]) && s.count(f->player[4].list_mzone[3]), "3: Extra Monster Zone arrows reach both teams' zones in that column");
	s.clear();
	if (f->player[1].list_mzone[1]) f->player[1].list_mzone[1]->get_column_cards(&s);
	check(s.size() == 2 && s.count(wd) && s.count(f->player[4].list_mzone[3]), "3: a column runs across the field");
	// direct attacks: a player whose three Monster Zones are empty, whoever's monsters are there
	check(!f->trio_zones_empty(2, nullptr) && !f->trio_zones_empty(3, nullptr) && !f->trio_zones_empty(4, nullptr), "3: occupied zones protect");
	check(f->trio_zones_empty(0, nullptr) && f->trio_zones_empty(5, nullptr), "3: empty zones don't");
	// Spell/Trap Zone 2 is the whole team's; the Field Zone too
	new_card(pd, 55144522, 0, 0, LOCATION_SZONE, 2, POS_FACEDOWN);	// Pot of Greed
	check(!f->is_location_useable(1, LOCATION_SZONE, 2) && !f->is_location_useable(2, LOCATION_SZONE, 2) && f->is_location_useable(1, LOCATION_SZONE, 1), "3: Spell & Trap Zone 2 is shared by the team");
	card* sogen = ((duel*)pd)->new_card(86318356);
	sogen->owner = 1;
	f->add_card(1, sogen, LOCATION_SZONE, 5);
	check(f->get_field_card(0, LOCATION_FZONE, 0) == sogen && f->get_field_card(2, LOCATION_FZONE, 0) == sogen && !f->get_field_card(3, LOCATION_FZONE, 0), "3: a Field Spell is in the team's Field Zone");
	// a team's Pendulum Scales are every member's
	card* lscale = ((duel*)pd)->new_card(14105623);	// Odd-Eyes Arc Pendulum Dragon
	lscale->owner = 2;
	f->add_card(2, lscale, LOCATION_SZONE, 0, TRUE);
	check(lscale->current.pzone && f->in_own_pzone(lscale, 1) && f->in_own_pzone(lscale, 0) && !f->in_own_pzone(lscale, 3), "3: the left player's scale is the team's");
	check(f->get_field_card(1, LOCATION_PZONE, 0) == lscale && !f->get_field_card(1, LOCATION_PZONE, 1) && !f->get_field_card(3, LOCATION_PZONE, 0), "3: the centre player sees the team's scales");
	// a team shares its GY and banished cards
	for (int p : { 0, 1, 2, 3, 5 })
		new_card(pd, 32864, (uint8_t)p, (uint8_t)p, LOCATION_GRAVE, 0, POS_FACEUP);
	check(f->filter_field_card(0, LOCATION_GRAVE, 0, nullptr) == 3, "3: \"your GY\" is the team's");
	f->core.view.self = 1;
	f->core.view.opp = 4;
	f->core.view.focused = true;
	check(f->filter_field_card(1, 0, LOCATION_GRAVE, nullptr) == 2, "3: \"your opponent's GY\" is the opponent's team's");
	check(f->filter_field_card(1, 0, LOCATION_MZONE, nullptr) == 1, "3: \"your opponent's monsters\" are the chosen opponent's");
	f->private_touched = false;
	f->filter_field_card(1, 0, LOCATION_HAND, nullptr);
	check(f->private_touched, "3: looking at the opponent's hand is noticed");
	f->core.view.focused = false;
	end_duel(pd);
	if (!failures)
		printf("PASS\n");
	return failures ? 1 : 0;
}
