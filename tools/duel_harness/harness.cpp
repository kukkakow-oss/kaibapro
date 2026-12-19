// Headless duel harness for engine tests.
// Plays duels between random legal responders, one child process per duel, and reports
// results, script errors, invalid-response retries, crashes and hangs.
//
// Usage: harness CARDS_CDB DECK_FILE [first] [count] [jobs] [-v] [-t SECONDS] [-turns N]
// Run from a folder that holds ./script (the card scripts).

#include "ocgapi.h"
#include "card_data.h"
#include "common.h"
#include "duel.h"
#include "field.h"
#include "card.h"
#include "effect.h"

#include <sqlite3.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>
#include <sys/personality.h>

#include <algorithm>
#include <cstdarg>
#include <functional>
#include <cstdio>
#include <ctime>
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

// Same test the engine uses for a declared card name (copied from playerop.cpp).
static bool is_declarable(const card_data& cd, const std::vector<uint32_t>& opcode) {
	std::stack<int32_t> stack;
	for (auto it : opcode) {
		auto pop2 = [&](int32_t& l, int32_t& r) {
			r = stack.top(); stack.pop();
			l = stack.top(); stack.pop();
		};
		int32_t l, r;
		switch (it) {
		case OPCODE_ADD: if (stack.size() >= 2) { pop2(l, r); stack.push(l + r); } break;
		case OPCODE_SUB: if (stack.size() >= 2) { pop2(l, r); stack.push(l - r); } break;
		case OPCODE_MUL: if (stack.size() >= 2) { pop2(l, r); stack.push(l * r); } break;
		case OPCODE_DIV: if (stack.size() >= 2) { pop2(l, r); stack.push(r ? l / r : 0); } break;
		case OPCODE_AND: if (stack.size() >= 2) { pop2(l, r); stack.push(l && r); } break;
		case OPCODE_OR: if (stack.size() >= 2) { pop2(l, r); stack.push(l || r); } break;
		case OPCODE_NEG: if (stack.size() >= 1) { l = stack.top(); stack.pop(); stack.push(-l); } break;
		case OPCODE_NOT: if (stack.size() >= 1) { l = stack.top(); stack.pop(); stack.push(!l); } break;
		case OPCODE_ISCODE: if (stack.size() >= 1) { l = stack.top(); stack.pop(); stack.push(cd.code == (uint32_t)l); } break;
		case OPCODE_ISSETCARD: if (stack.size() >= 1) { l = stack.top(); stack.pop(); stack.push(cd.is_setcode(l)); } break;
		case OPCODE_ISTYPE: if (stack.size() >= 1) { l = stack.top(); stack.pop(); stack.push(cd.type & l); } break;
		case OPCODE_ISRACE: if (stack.size() >= 1) { l = stack.top(); stack.pop(); stack.push(cd.race & l); } break;
		case OPCODE_ISATTRIBUTE: if (stack.size() >= 1) { l = stack.top(); stack.pop(); stack.push(cd.attribute & l); } break;
		default: stack.push(it); break;
		}
	}
	if (stack.size() != 1 || stack.top() == 0)
		return false;
	return cd.code == CARD_MARINE_DOLPHIN || cd.code == CARD_TWINKLE_MOSS
		|| (!cd.alias && (cd.type & (TYPE_MONSTER | TYPE_TOKEN)) != (TYPE_MONSTER | TYPE_TOKEN));
}

// ---------------------------------------------------------------- logging from the engine

static std::vector<std::string> g_engine_log;
static bool g_opt_verbose_early = false;

static uint32_t harness_message_handler(intptr_t pduel, uint32_t type) {
	char buf[1024];
	get_log_message(pduel, buf);
	g_engine_log.push_back(std::string(type == 1 ? "E " : "D ") + buf);
	if (g_opt_verbose_early)
		std::fprintf(stderr, "%s %s\n", type == 1 ? "ERROR" : "DEBUG", buf);
	return 0;
}

// ---------------------------------------------------------------- options

struct Options {
	bool verbose = false;
	int timeout = 60;
	int max_turns = 60;
	int max_responses = 40000;
	int players = 2;
	std::string replay_dir;	// -replay DIR: save each duel as DIR/duel_ID.yrp for the game's replay mode
	uint32_t duel_flags = 0;
	int rule = 5;
	int start_lp = 8000;
	int start_hand = 5;
	int draw_count = 1;
	// -teams FORMAT: four-player duels as team matches: ffa, 2v2, 1v1v2, 1v3, or random (one
	// of the four for each duel), with teams and starting LP set up as the game's host does
	std::string teams;
	// -speed: four-player duels on the Speed Square field (DUEL_SPEED_SQUARE)
	bool speed = false;
};
static Options g_opt;

// Four players: one duel's teams (team number per seat), name-box colours (0 none, 1 red,
// 2 blue, 3 yellow) and starting LP, as the game's host picks them (FourDuel::PickTeams).
struct TeamSetup {
	int format = 0;	// 0 free-for-all, 1 2v2, 2 1v1v2, 3 1v3
	uint8_t team[4]{ 0, 1, 2, 3 };
	uint8_t colour[4]{};
	int lp[4]{};
};
static TeamSetup pick_teams(std::mt19937& rng, int format, int start_lp) {
	TeamSetup t;
	if (format < 0 || format > 3)
		format = (int)(rng() % 4);
	t.format = format;
	for (int seat = 0; seat < 4; ++seat)
		t.lp[seat] = start_lp;
	if (format == 0)
		return t;
	// the teams' sizes, filled in a random seat order (seating is random too)
	static const int sizes[4][3] = { { 1, 1, 1 }, { 2, 2, 0 }, { 2, 1, 1 }, { 1, 3, 0 } };
	int order[4] = { 0, 1, 2, 3 };
	std::shuffle(order, order + 4, rng);
	uint8_t colours[3] = { 1, 2, 3 };	// red, blue, yellow
	if (format == 2)
		std::shuffle(colours, colours + 3, rng);	// the pair any of the three, the solos the other two
	else if (rng() & 1)
		std::swap(colours[0], colours[1]);	// two teams: red and blue, either way round
	int k = 0;
	for (int g = 0; g < 3; ++g) {
		int n = sizes[format][g];
		for (int i = 0; i < n; ++i, ++k) {
			int seat = order[k];
			t.team[seat] = colours[g];
			t.colour[seat] = colours[g];
			if (n == 1)	// on their own: twice the LP
				t.lp[seat] = start_lp * 2;
			else if (n == 3)	// the three in a 1v3: half
				t.lp[seat] = start_lp / 2;
		}
	}
	return t;
}
static int team_format(const std::string& s) {
	if (s == "ffa") return 0;
	if (s == "2v2") return 1;
	if (s == "1v1v2") return 2;
	if (s == "1v3") return 3;
	return -1;	// random
}

// ---------------------------------------------------------------- a duel

struct Deck {
	std::vector<uint32_t> main, extra;
};

struct Reader {
	const uint8_t* p;
	const uint8_t* end;
	bool bad = false;
	uint8_t u8() { if (p + 1 > end) { bad = true; return 0; } return *p++; }
	uint16_t u16() { if (p + 2 > end) { bad = true; return 0; } uint16_t v; std::memcpy(&v, p, 2); p += 2; return v; }
	uint32_t u32() { if (p + 4 > end) { bad = true; return 0; } uint32_t v; std::memcpy(&v, p, 4); p += 4; return v; }
	void skip(size_t n) { if (p + n > end) { bad = true; p = end; } else p += n; }
};

struct DuelResult {
	int outcome = 0;      // 0 finished, 1 turn cap, 2 response cap, 3 stuck on retries, 4 bad message
	int winner = -1;      // player, or 2 for a draw (four players: 4 for a draw)
	std::string out_order;	// four players: who was eliminated, in order
	int win_reason = 0;
	int turns = 0;
	int responses = 0;
	int retries = 0;
	uint64_t hash = 1469598103934665603ull;   // FNV-1a of every engine message and every answer
	std::string note;
	void mix(const uint8_t* p, size_t n) { for (size_t i = 0; i < n; ++i) { hash ^= p[i]; hash *= 1099511628211ull; } }
};

class Duel {
public:
	Duel(uint32_t seed, const std::vector<Deck>& decks) : rng(seed), seed(seed), decks(decks) {}
	DuelResult run();
	std::vector<uint8_t> replay;	// the replay file (when recording), header first
	bool recording = false;

	// Network bot (-net): the same random answers, for a duel run by a game's host.
	// answer() puts the reply to a selection message in out.
	bool answer(const uint8_t* msg, size_t len, std::vector<uint8_t>& out) {
		net_out = &out;
		out.clear();
		bool ok = respond(msg, len);
		net_out = nullptr;
		return ok && !out.empty();
	}
	void set_players(int n) { players = n; }
	void new_turn(int p) {
		turn_player = p;
		++res.turns;
		actions_this_turn = attacks_this_turn = chains_this_turn = 0;
	}
	void player_out(int p) { if (p >= 0 && p < 6) in_duel[p] = false; }
	TeamSetup teams;
	bool has_teams = false;
	bool opponents(int p, int q) const {
		if (three)
			return p != q && p >= 0 && p < 6 && q >= 0 && q < 6 && p / 3 != q / 3;
		return p != q && p >= 0 && p < 4 && q >= 0 && q < 4 && teams.team[p] != teams.team[q];
	}
	void team_bug(const char* what) {
		std::string tag = std::string(" TEAMBUG:") + what;
		if (team_errors.find(tag) == std::string::npos)
			team_errors += tag;
	}
	std::string team_errors;
	bool choosing_attack_target[6]{};
	bool declaring_attack = false;	// the last battle command was an attack, not yet declared
	// Five-a-side (a deck line with ten decks: team 0 is decks 1-5, team 1 decks 6-10, each in
	// turn order): the member playing for each team, the first team, the attacker's column, and
	// rule failures found (FIVEBUG:...).
	bool five = false;
	int member[2]{};
	int first_team = -1;
	int attacker_col = -1;
	int five_attack_checks = 0, five_place_checks = 0;
	std::string five_errors;
	void five_bug(const char* what) {
		std::string tag = std::string(" FIVEBUG:") + what;
		if (five_errors.find(tag) == std::string::npos)
			five_errors += tag;
	}
	static int zone_col(int loc, int seq) { return (loc == 0x04 && seq >= 5) ? (seq == 5 ? 1 : 3) : seq; }
	// Three-a-side (a deck line with six decks: seats 0-2 the near team's right, centre and left
	// players, 3-5 the far team's; THREE_A_SIDE.md): rule checks (THREEBUG:...): turn order, no
	// attack before everyone has had a turn, attacks only by the turn player's monsters, direct
	// attacks only on an opponent whose three Monster Zones are empty, no card in a zone its
	// controller doesn't have, never two cards in one place, no teammate's monster offered as a
	// Tribute, the duel over only when a team is out (a team whose centre player is out is out).
	bool three = false;
	bool attack_chosen = false;	// the last battle command was an attack, not yet seen in MSG_ATTACK (target choices may come between)
	int three_attack_checks = 0, three_field_checks = 0, three_tribute_checks = 0, three_direct = 0;
	int three_across = 0, three_private = 0;
	int three_pend[3]{};	// Pendulum Summons by the right, centre and left players	// chain links with deck/hand categories: aimed at the player across, all
	// Draw Phase draws of the expected size and not (a centre player with a teammate out draws 1
	// more: those counted apart), and a lone centre player's turns (both teammates out): all, and
	// those with 2 or more Normal Summons/Sets (they may make 1 more); other turns with 2 or more
	int three_draw_ok = 0, three_draw_bad = 0, three_bonus_ok = 0, three_bonus_bad = 0;
	int three_lone_turns = 0, three_lone_double = 0, three_other_double = 0;
	int teammates_out(int p) const {
		if (p < 0 || p >= 6 || p % 3 != 1)
			return 0;
		return (in_duel[p / 3 * 3] ? 0 : 1) + (in_duel[p / 3 * 3 + 2] ? 0 : 1);
	}
	std::string three_errors;
	// HINT_BOT_STATS: the indexes received since the last prompt (they must be 0, 1, 2... for each
	// listed effect), effects seen that only change ATK/DEF, and prompts whose hints didn't match
	std::vector<uint32_t> stats_hints;
	int stats_only = 0, stats_bad = 0;
	// HINT_BOT_EQUIP: each activation flagged BOT_CHAIN_EQUIP must get one before MSG_CHAINED,
	// and no other: what the scripts said (unknown, this card, another card) and mismatches
	bool equip_pending = false;
	int equip_said[4]{}, equip_bad = 0;
	uint32_t last_chain_code = 0;
	void check_stats_hints(int listed) {
		bool ok = (int)stats_hints.size() == listed;
		for (size_t i = 0; ok && i < stats_hints.size(); ++i) {
			uint32_t d = stats_hints[i];
			if ((d & 0xffff) != i || !(d & 0x80000))
				ok = false;
			else if ((d & 0x30000) && !(d & 0x40000))
				++stats_only;
		}
		if (!ok)
			++stats_bad;
		stats_hints.clear();
	}
	void three_bug(const char* what) {
		std::string tag = std::string(" THREEBUG:") + what;
		if (three_errors.find(tag) == std::string::npos)
			three_errors += tag;
	}
	std::string three_note() const {
		return " three a" + std::to_string(three_attack_checks) + " d" + std::to_string(three_direct) + " f" + std::to_string(three_field_checks)
			+ " t" + std::to_string(three_tribute_checks) + " x" + std::to_string(three_across) + "/" + std::to_string(three_private)
			+ " p" + std::to_string(three_pend[0]) + "/" + std::to_string(three_pend[1]) + "/" + std::to_string(three_pend[2])
			+ " dr" + std::to_string(three_draw_ok) + "/" + std::to_string(three_draw_bad)
			+ " c" + std::to_string(three_bonus_ok) + "/" + std::to_string(three_bonus_bad)
			+ " n" + std::to_string(three_lone_double) + "/" + std::to_string(three_lone_turns) + "/" + std::to_string(three_other_double) + three_errors;
	}
	static uint32_t three_zones(int p) {	// zone flags: Monster Zones bits 0-6, Spell/Trap Zones bits 8-13
		static const uint32_t z[3] = { 0x58 | (0x3cu << 8), 0x0e | (0x2eu << 8), 0x23 | (0x27u << 8) };
		return z[p % 3];
	}
	// the cells of the field (written as each player's names for them, independently of the engine)
	struct Cell { int n; int p[3]; int loc; int seq[3]; };
	std::vector<Cell> three_cells() const {
		std::vector<Cell> cells;
		for (int b = 0; b < 6; b += 3) {
			int R = b, C = b + 1, L = b + 2, otherR = 3 - b, otherL = 5 - b;
			cells.push_back({ 1, { L }, 0x04, { 0 } });
			cells.push_back({ 2, { L, C }, 0x04, { 1, 1 } });
			cells.push_back({ 1, { C }, 0x04, { 2 } });
			cells.push_back({ 2, { C, R }, 0x04, { 3, 3 } });
			cells.push_back({ 1, { R }, 0x04, { 4 } });
			cells.push_back({ 1, { L }, 0x08, { 0 } });
			cells.push_back({ 2, { L, C }, 0x08, { 1, 1 } });
			cells.push_back({ 3, { L, C, R }, 0x08, { 2, 2, 2 } });
			cells.push_back({ 2, { C, R }, 0x08, { 3, 3 } });
			cells.push_back({ 1, { R }, 0x08, { 4 } });
			cells.push_back({ 3, { L, C, R }, 0x08, { 5, 5, 5 } });
			if (b == 0) {	// the Extra Monster Zones: each team's left one is the other's right one
				cells.push_back({ 2, { L, otherR }, 0x04, { 5, 6 } });
				cells.push_back({ 2, { R, otherL }, 0x04, { 6, 5 } });
			}
		}
		return cells;
	}
	// q's three Monster Zones hold no monster (an attacker's target for a direct attack)
	bool three_open(int q) const {
		field* f = ((duel*)pd)->game_field;
		for (const Cell& c : three_cells()) {
			if (c.loc != 0x04)
				continue;
			bool mine = false;
			for (int i = 0; i < c.n; ++i)
				if (c.p[i] == q)
					mine = true;
			if (!mine)
				continue;
			for (int i = 0; i < c.n; ++i) {
				card* m = f->player[c.p[i]].list_mzone[c.seq[i]];
				if (m && !m->is_affected_by_effect(EFFECT_IGNORE_BATTLE_TARGET))	// (some monsters don't stop direct attacks)
					return false;
			}
		}
		return true;
	}
	void three_check_field() {
		field* f = ((duel*)pd)->game_field;
		++three_field_checks;
		for (int p = 0; p < 6; ++p) {
			uint32_t have = three_zones(p);
			for (int s = 0; s < 7; ++s)
				if (f->player[p].list_mzone[s] && !(have & (1u << s)))
					three_bug("monster-zone-missing");
			for (int s = 0; s < 8; ++s)
				if (f->player[p].list_szone[s] && !(have & (0x100u << s)))
					three_bug("szone-missing");
		}
		for (const Cell& c : three_cells()) {
			int cards = 0;
			for (int i = 0; i < c.n; ++i)
				if ((c.loc == 0x04 ? f->player[c.p[i]].list_mzone : f->player[c.p[i]].list_szone)[c.seq[i]])
					++cards;
			if (cards > 1)
				three_bug(c.loc == 0x04 ? "two-monsters-one-zone" : "two-cards-one-szone");
		}
	}
	// Speed Square (-speed): rule checks (SSBUG:...): attacks only on the players the attacker's
	// zone faces; no card in Monster Zones 0 or 4; only Pendulum Scales in Spell/Trap Zones 0
	// and 4; never two cards in one place.
	bool speed = false;
	int ss_attack_checks = 0, ss_field_checks = 0, ss_tribute_checks = 0;
	std::string ss_errors;
	void ss_bug(const char* what) {
		std::string tag = std::string(" SSBUG:") + what;
		if (ss_errors.find(tag) == std::string::npos)
			ss_errors += tag;
	}
	std::string ss_note() const {
		return " ss a" + std::to_string(ss_attack_checks) + " f" + std::to_string(ss_field_checks)
			+ " t" + std::to_string(ss_tribute_checks) + ss_errors;
	}
	static uint32_t ss_attack_players(int p, int seq) {
		switch (seq) {
		case 1: return 1u << ((p + 1) % 4);
		case 2: return 1u << ((p + 2) % 4);
		case 3: return 1u << ((p + 3) % 4);
		case 5: case 6: return 0xfu & ~(1u << p);
		}
		return 0;
	}
	void ss_check_field() {
		field* f = ((duel*)pd)->game_field;
		++ss_field_checks;
		for (int p = 0; p < 4; ++p) {
			if (f->player[p].list_mzone[0] || f->player[p].list_mzone[4])
				ss_bug("mzone-0-4");
			for (int s : { 0, 4 }) {
				card* c = f->player[p].list_szone[s];
				if (c && !(c->data.type & TYPE_PENDULUM))
					ss_bug("szone-0-4");
			}
			for (uint8_t loc : { (uint8_t)LOCATION_MZONE, (uint8_t)LOCATION_SZONE }) {
				const card_vector& list = loc == LOCATION_MZONE ? f->player[p].list_mzone : f->player[p].list_szone;
				for (int s = 0; s < 7 && s < (int)list.size(); ++s) {
					if (!list[s])
						continue;
					int32_t x, y;
					if (!f->grid_point((uint8_t)p, loc, (uint8_t)s, &x, &y))
						continue;
					uint8_t ps[4], qs[4];
					int n = f->grid_zones_at(x, y, loc, ps, qs), cards = 0;
					for (int i = 0; i < n; ++i) {
						const card_vector& l2 = loc == LOCATION_MZONE ? f->player[ps[i]].list_mzone : f->player[ps[i]].list_szone;
						if (qs[i] < l2.size() && l2[qs[i]])
							++cards;
					}
					if (cards > 1)
						ss_bug(loc == LOCATION_MZONE ? "two-monsters-one-zone" : "two-cards-one-szone");
				}
			}
		}
	}

private:
	std::mt19937 rng;
	uint32_t seed;
	std::vector<Deck> decks;
	intptr_t pd = 0;
	DuelResult res;

	int players = 2;
	bool in_duel[6] = { true, true, true, true, true, true };
	int turn_player = 0;
	int actions_this_turn = 0;
	// 1v3 (DUEL_SOLO_HANDICAP): the seat on their own (-1 if none), the phase, whether this turn's
	// Draw Phase draw has been seen, Normal Summons/Sets this turn, and what was seen: Draw Phase
	// draws of the expected size and not, and turns with 2 or more Normal Summons (solo, others)
	int solo = -1, phase = 0;
	bool turn_drew = false;
	int normal_summons = 0;
	int solo_draw_ok = 0, solo_draw_bad = 0, other_draw_ok = 0, other_draw_bad = 0, solo_double = 0, other_double = 0;
	void end_turn_summons() {
		if (solo >= 0 && normal_summons >= 2)
			++(turn_player == solo ? solo_double : other_double);
		if (three && res.turns > 0) {
			bool lone = teammates_out(turn_player) == 2;
			if (lone)
				++three_lone_turns;
			if (normal_summons >= 2)
				++(lone ? three_lone_double : three_other_double);
		}
		normal_summons = 0;
	}
	int attacks_this_turn = 0;
	int chains_this_turn = 0;
	std::vector<uint8_t> last_select;
	int retry_streak = 0;
	std::map<int, int> retries_by_msg;
	std::set<uint32_t> activated;

	int rnd(int n) { return n <= 0 ? 0 : (int)(rng() % (uint32_t)n); }
	// The opponent half of a zone choice: the other player (four players: the next one still in).
	int next_in_duel(int p) {
		if (players == 2) return 1 - p;
		for (int k = 1; k < players; ++k) if (in_duel[(p + k) % players]) return (p + k) % players;
		return p;
	}
	bool chance(double p) { return std::uniform_real_distribution<double>(0, 1)(rng) < p; }
	void log(const char* fmt, ...) __attribute__((format(printf, 2, 3)));

	// Returns 0 to keep processing, 1 when the duel ended, -1 on a bad message.
	int analyze(const uint8_t* buf, int len);
	bool respond(const uint8_t* msg, size_t len);
	void record(const void* p, size_t n) {
		if (recording)
			replay.insert(replay.end(), (const uint8_t*)p, (const uint8_t*)p + n);
	}
	void record_i32(int32_t v) { record(&v, 4); }
	void record_answer(const void* p, size_t n) {
		uint8_t len = (uint8_t)std::min<size_t>(n, 64);
		record(&len, 1);
		record(p, len);
	}
	std::vector<uint8_t>* net_out = nullptr;	// network bot: where the answer goes
	void respond_i(int32_t v) {
		if (net_out) {
			net_out->assign((const uint8_t*)&v, (const uint8_t*)&v + 4);
			log("  -> %d\n", v);
			return;
		}
		set_responsei(pd, v); res.mix((const uint8_t*)&v, 4); record_answer(&v, 4); log("  -> %d\n", v);
	}
	void respond_b(const std::vector<uint8_t>& b) {
		if (net_out) {
			*net_out = b;
			return;
		}
		uint8_t buf[256]{};
		std::memcpy(buf, b.data(), std::min<size_t>(b.size(), sizeof buf));
		set_responseb(pd, buf);
		record_answer(buf, b.size());
		res.mix(b.data(), b.size());
		if (g_opt.verbose) {
			std::fprintf(stderr, "  -> [");
			for (auto x : b) std::fprintf(stderr, " %d", x);
			std::fprintf(stderr, " ]\n");
		}
	}
	std::vector<int> pick_indices(int n, int k) {
		std::vector<int> idx(n);
		for (int i = 0; i < n; ++i) idx[i] = i;
		std::shuffle(idx.begin(), idx.end(), rng);
		idx.resize(std::min(n, k));
		return idx;
	}
	bool respond_sum(Reader& r);
	int count_bits(uint32_t v) { int c = 0; while (v) { c += v & 1; v >>= 1; } return c; }
	uint32_t pick_bits(uint32_t avail, int count) {
		std::vector<uint32_t> bits;
		for (int i = 0; i < 32; ++i) if (avail & (1u << i)) bits.push_back(1u << i);
		std::shuffle(bits.begin(), bits.end(), rng);
		uint32_t v = 0;
		for (int i = 0; i < count && i < (int)bits.size(); ++i) v |= bits[i];
		return v;
	}
};

void Duel::log(const char* fmt, ...) {
	if (!g_opt.verbose)
		return;
	va_list ap;
	va_start(ap, fmt);
	std::vfprintf(stderr, fmt, ap);
	va_end(ap);
}

DuelResult Duel::run() {
	// A deck line with four decks is a four-player duel (six: three-a-side).
	players = decks.size() >= 4 ? 4 : 2;
	five = decks.size() >= 10;
	if (five)
		players = 2;
	three = decks.size() == 6;
	if (three)
		players = 6;
	has_teams = players == 4 && !g_opt.teams.empty();
	if (has_teams) {
		std::mt19937 trng(seed ^ 0x7ea5u);
		teams = pick_teams(trng, team_format(g_opt.teams), g_opt.start_lp);
	}
	recording = !g_opt.replay_dir.empty() && !five && !three;	// no five-a-side or three-a-side replays from here yet
	if (recording) {
		// The game's replay mode starts the engine with std::mt19937(header seed)(), like its host.
		struct {
			uint32_t id = 0x31707279, version = 0x1361, flag, seed, datasize = 0, start_time = 0;
			uint8_t props[8]{};
		} header;
		header.flag = 0x10 | (players == 4 ? 0x20 : 0) | (has_teams && teams.format ? 0x40 : 0);	// REPLAY_UNIFORM, REPLAY_FOUR_PLAYER, REPLAY_TEAMS
		header.seed = seed;
		header.start_time = (uint32_t)std::time(nullptr);	// the date the game's replay list shows
		record(&header, sizeof header);
		for (int p = 0; p < players; ++p) {
			uint16_t name[20]{};
			std::string n = "Player " + std::to_string(p + 1);
			for (size_t i = 0; i < n.size() && i < 19; ++i)
				name[i] = (uint16_t)n[i];
			record(name, sizeof name);
		}
		pd = create_duel(std::mt19937(seed)());
	} else
		pd = create_duel(seed);
	if (players > 2)
		set_player_count(pd, players);
	if (has_teams)
		for (int p = 0; p < 4; ++p)
			set_player_team(pd, p, teams.team[p]);
	if (three)
		for (int p = 0; p < 6; ++p)
			set_player_team(pd, p, p / 3);
	for (int p = 0; p < players; ++p) {
		int lp = has_teams ? teams.lp[p] : g_opt.start_lp;
		if (three && p % 3 == 1)
			lp *= 2;	// three-a-side: the centre player has twice the LP
		set_player_info(pd, p, lp, g_opt.start_hand, g_opt.draw_count);
	}
	uint32_t options = ((uint32_t)g_opt.rule << 16) | g_opt.duel_flags;
	speed = g_opt.speed && players == 4;
	if (speed)
		options |= 0x200;	// DUEL_SPEED_SQUARE
	if (five)
		options |= 0x20 | 0x4000 | 0x2000;	// DUEL_TAG_MODE | DUEL_SPLIT_ZONES | DUEL_FIVE_A_SIDE
	if (three)
		options |= 0x400;	// DUEL_THREE_A_SIDE
	if (has_teams && teams.format == 3) {
		options |= 0x1000;	// DUEL_SOLO_HANDICAP
		for (int p = 0; p < 4; ++p) {
			int same = 0;
			for (int q = 0; q < 4; ++q)
				same += teams.team[q] == teams.team[p];
			if (same == 1)
				solo = p;
		}
	}
	record_i32(g_opt.start_lp);
	record_i32(g_opt.start_hand);
	record_i32(g_opt.draw_count);
	record_i32((int32_t)options);
	if (has_teams && teams.format) {
		// REPLAY_TEAMS: each seat's team, name-box colour and starting LP
		record(teams.team, 4);
		record(teams.colour, 4);
		for (int p = 0; p < 4; ++p)
			record_i32(teams.lp[p]);
	}
	if (five) {
		for (int t = 0; t < 2; ++t) {
			for (int m = 0; m < 5; ++m) {
				const Deck& d = decks[t * 5 + m];
				for (int pass = 0; pass < 2; ++pass) {
					const auto& list = pass ? d.extra : d.main;
					uint8_t loc = pass ? LOCATION_EXTRA : LOCATION_DECK;
					for (auto it = list.rbegin(); it != list.rend(); ++it) {
						if (m == 0)
							new_card(pd, *it, t, t, loc, 0, POS_FACEDOWN_DEFENSE);
						else
							new_squad_card(pd, *it, t, m, loc);
					}
				}
			}
		}
	}
	for (int p = 0; p < (int)decks.size() && p < players && !five; ++p) {
		record_i32((int32_t)decks[p].main.size());
		for (auto it = decks[p].main.rbegin(); it != decks[p].main.rend(); ++it) {
			new_card(pd, *it, p, p, LOCATION_DECK, 0, POS_FACEDOWN_DEFENSE);
			record_i32((int32_t)*it);
		}
		record_i32((int32_t)decks[p].extra.size());
		for (auto it = decks[p].extra.rbegin(); it != decks[p].extra.rend(); ++it) {
			new_card(pd, *it, p, p, LOCATION_EXTRA, 0, POS_FACEDOWN_DEFENSE);
			record_i32((int32_t)*it);
		}
	}
	start_duel(pd, options);
	static uint8_t buf[0x20000];
	for (;;) {
		uint32_t result = process(pd);
		int len = result & PROCESSOR_BUFFER_LEN;
		uint32_t flag = result & PROCESSOR_FLAG;
		if (len > 0) {
			if (len > (int)sizeof buf) {
				res.outcome = 4;
				res.note = "message buffer too long";
				break;
			}
			get_message(pd, buf);
			res.mix(buf, len);
			if (g_opt.verbose && std::getenv("HARNESS_HEX")) {
				std::fprintf(stderr, "HEX");
				for (int i = 0; i < len; ++i) std::fprintf(stderr, " %02x", buf[i]);
				std::fprintf(stderr, "\n");
			}
			int st = analyze(buf, len);
			if (speed)
				ss_check_field();
			if (three)
				three_check_field();
			if (st != 0)
				break;
		}
		if (flag == PROCESSOR_END) {
			res.note = "engine ended without a winner";
			res.outcome = 4;
			break;
		}
		if (res.turns > g_opt.max_turns) {
			res.outcome = 1;
			if (five)
				res.note += " five a" + std::to_string(five_attack_checks) + " p" + std::to_string(five_place_checks) + five_errors;
			if (speed)
				res.note += ss_note();
			if (three)
				res.note += three_note();
			break;
		}
		if (res.responses > g_opt.max_responses) {
			res.outcome = 2;
			break;
		}
	}
	end_duel(pd);
	if (stats_bad)
		res.note += " STATSBUG" + std::to_string(stats_bad);
	if (equip_bad)
		res.note += " EQUIPBUG" + std::to_string(equip_bad);
	if (std::getenv("HARNESS_STATS"))
		res.note += " stats-only" + std::to_string(stats_only) + " equip" + std::to_string(equip_said[0])
			+ "/" + std::to_string(equip_said[1]) + "/" + std::to_string(equip_said[2]) + "/" + std::to_string(equip_said[3]);
	return res;
}

int Duel::analyze(const uint8_t* msgbuf, int len) {
	Reader r{msgbuf, msgbuf + len};
	while (r.p < r.end) {
		const uint8_t* start = r.p;
		uint8_t type = r.u8();
		int count;
		switch (type) {
		case MSG_RETRY: {
			++res.retries;
			++retries_by_msg[last_select.empty() ? 0 : last_select[0]];
			log("RETRY (msg %d)\n", last_select.empty() ? 0 : last_select[0]);
			if (++retry_streak > 40) {
				res.outcome = 3;
				char note[128];
				std::snprintf(note, sizeof note, "stuck retrying message %d", last_select.empty() ? 0 : last_select[0]);
				res.note = note;
				return 1;
			}
			if (last_select.empty() || !respond(last_select.data(), last_select.size())) {
				res.outcome = 4;
				res.note = "retry with nothing to answer";
				return -1;
			}
			return 0;
		}
		case MSG_HINT: {
			int ht = r.u8(); int hp = r.u8(); uint32_t hd = r.u32();
			if (ht == 3 && hp >= 0 && hp < 6)	// HINT_SELECTMSG
				choosing_attack_target[hp] = (hd == 549);
			if (ht == 22)	// HINT_BOT_STATS
				stats_hints.push_back(hd);
			if (ht == 20) {	// HINT_BOT_CHAIN
				if (equip_pending)
					++equip_bad;
				equip_pending = (hd & 0x8) != 0;
			}
			if (ht == 23) {	// HINT_BOT_EQUIP
				if (!equip_pending || hd > 3)
					++equip_bad;
				else
					++equip_said[hd];
				equip_pending = false;
				if (std::getenv("HARNESS_EQUIPLOG"))
					std::fprintf(stderr, "EQUIPHINT %u %u\n", last_chain_code, hd);
			}
			break;
		}
		case MSG_WIN: {
			res.winner = r.u8();
			res.win_reason = r.u8();
			res.outcome = 0;
			if (five)
				res.note += " five a" + std::to_string(five_attack_checks) + " p" + std::to_string(five_place_checks) + five_errors;
			log("WIN player %d reason %d\n", res.winner, res.win_reason);
			if (players > 2)
				res.note = "out:" + res.out_order;
			if (speed)
				res.note += ss_note();
			if (three) {
				// everyone still in is on the winner's team, and a team without its centre player is out
				if (res.win_reason <= 3 && res.winner < 6) {
					for (int p = 0; p < 6; ++p)
						if (in_duel[p] && opponents(res.winner, p))
							three_bug("win");
				}
				for (int c = 1; c < 6; c += 3)
					if (!in_duel[c] && (in_duel[c - 1] || in_duel[c + 1]))
						three_bug("centre-out");
				res.note += three_note();
			}
			if (has_teams) {
				// everyone still in must be on the winner's team (a card win, such as Exodia,
				// can end it early, so opponents may be left then)
				if (res.win_reason <= 2 && res.winner < 4) {
					for (int p = 0; p < 4; ++p)
						if (in_duel[p] && opponents(res.winner, p))
							team_bug("win");
				}
				char t[40];
				std::snprintf(t, sizeof t, " teams:%d%d%d%d f%d", teams.team[0], teams.team[1], teams.team[2], teams.team[3], teams.format);
				char u[96] = "";
				if (solo >= 0) {
					// 1v3: solo s<draws as expected>/<not> n<turns with 2+ Normal Summons>, the others o...
					end_turn_summons();
					std::snprintf(u, sizeof u, " solo%d s%d/%d n%d o%d/%d n%d", solo, solo_draw_ok, solo_draw_bad, solo_double,
						other_draw_ok, other_draw_bad, other_double);
					if (solo_draw_bad)
						team_bug("solo-draw");
					if (other_draw_bad)
						team_bug("draw");
				}
				res.note += t + team_errors + u;
			}
			return 1;
		}
		case MSG_PLAYER_OUT: {
			int p = r.u8();
			int reason = r.u8();
			if (p >= 0 && p < 6)
				in_duel[p] = false;
			if (three && reason == 3 && p >= 0 && p < 6 && in_duel[p / 3 * 3 + 1])
				three_bug("team-out-with-centre-in");
			res.out_order += std::to_string(p);
			log("OUT player %d reason %d\n", p, reason);
			break;
		}
		case MSG_SELECT_BATTLECMD:
		case MSG_SELECT_IDLECMD:
		case MSG_SELECT_EFFECTYN:
		case MSG_SELECT_YESNO:
		case MSG_SELECT_CARD:
			if (five && type == MSG_SELECT_CARD) {
				// five-a-side: only monsters straight across from the attacker
				Reader o5{start + 1, msgbuf + len};
				int sp = o5.u8();
				if (sp >= 0 && sp < 2 && choosing_attack_target[sp] && declaring_attack && sp == turn_player && attacker_col >= 0) {
					++five_attack_checks;
					o5.skip(3);
					int c5 = o5.u8();
					for (int i = 0; i < c5 && !o5.bad; ++i) {
						o5.u32();
						o5.u8(); int l5 = o5.u8(); int s5 = o5.u8(); o5.skip(1);
						if (4 - zone_col(l5, s5) != attacker_col)
							five_bug("attack-column");
					}
				}
				if (sp >= 0 && sp < 2)
					choosing_attack_target[sp] = false;
			}
			if (has_teams || three) {
				// choosing an attack target: only opponents' monsters
				Reader o{start + 1, msgbuf + len};
				int sp = o.u8();
				if (sp >= 0 && sp < 6 && choosing_attack_target[sp] && declaring_attack && sp == turn_player) {
					o.skip(3);
					int c = o.u8();
					for (int i = 0; i < c && !o.bad; ++i) {
						o.u32();
						int cc = o.u8();
						o.skip(3);
						if (!opponents(sp, cc))
							team_bug("attack-choice");
					}
				}
				if (sp >= 0 && sp < 6)
					choosing_attack_target[sp] = false;
			}
			declaring_attack = false;
			goto selection;
		case MSG_SELECT_OPTION:
			if (has_teams) {
				// "attack Player N directly" / "Player N is the opponent": never a teammate
				Reader o{start + 1, msgbuf + len};
				int sp = o.u8();
				int c = o.u8();
				for (int i = 0; i < c && !o.bad; ++i) {
					uint32_t desc = o.u32();
					if (desc >= 1690 && desc <= 1697 && !opponents(sp, (int)((desc - 1690) % 4)))
						team_bug("opponent-choice");
				}
			}
			if (three) {
				// six players: "attack Player N directly" (1700-1705) only an open opponent,
				// "Player N is the opponent" (1706-1711) never a teammate
				Reader o{start + 1, msgbuf + len};
				int sp = o.u8();
				int c = o.u8();
				field* f = ((duel*)pd)->game_field;
				bool anyone = f->core.attack_player || (f->core.attacker && f->core.attacker->is_affected_by_effect(EFFECT_DIRECT_ATTACK));
				for (int i = 0; i < c && !o.bad; ++i) {
					uint32_t desc = o.u32();
					if (desc >= 1690 && desc <= 1699)
						three_bug("four-player-option");
					if (anyone)
						continue;	// may attack any opponent directly
					if (desc >= 1700 && desc <= 1711 && !opponents(sp, (int)((desc - 1700) % 6)))
						three_bug("opponent-choice");
					if (desc >= 1700 && desc <= 1705 && !three_open((int)(desc - 1700))) {
						log("direct-choice-not-open: player %d offered %u\n", sp, desc);
						three_bug("direct-choice-not-open");
					}
				}
			}
			// fall through
		case MSG_SELECT_TRIBUTE:
			if (three && type == MSG_SELECT_TRIBUTE) {
				// three-a-side: never a teammate's monster; an opponent's only with an effect that
				// allows it (on the monster, or Soul Exchange / Ra - Sphere Mode in the hand)
				Reader ot{start + 1, msgbuf + len};
				int sp = ot.u8();
				ot.skip(3);
				int ct = ot.u8();
				field* f = ((duel*)pd)->game_field;
				bool allowed = sp < 0 || sp > 5;
				if (!allowed)
					for (card* hc : f->player[sp].list_hand)
						if (hc->is_affected_by_effect(EFFECT_ADD_EXTRA_TRIBUTE) || hc->get_code() == 10000080)
							allowed = true;
				for (int i = 0; i < ct && !ot.bad; ++i) {
					ot.u32();
					int cc = ot.u8(), cl = ot.u8(), cs = ot.u8();
					ot.skip(1);
					if (cc == sp || cl != LOCATION_MZONE || cc < 0 || cc > 5 || cs > 6)
						continue;
					++three_tribute_checks;
					if (!opponents(sp, cc)) {
						three_bug("tribute-teammate");
						continue;
					}
					card* pc = f->player[cc].list_mzone[cs];
					if (!allowed && !(pc && (pc->is_affected_by_effect(EFFECT_EXTRA_RELEASE) || pc->is_affected_by_effect(EFFECT_EXTRA_RELEASE_SUM))))
						three_bug("tribute-opponent");
				}
			}
			if (speed && type == MSG_SELECT_TRIBUTE) {
				// Speed Square: someone else's monster may only be Tributed from one of the
				// selecting player's Main Monster Zones (1-3), unless an effect allows it (on
				// the monster itself, or one in the hand that may take any monster as a Tribute
				// (Soul Exchange's EFFECT_ADD_EXTRA_TRIBUTE), or Ra - Sphere Mode, summoned to
				// the opponent's side with their monsters)
				Reader ot{start + 1, msgbuf + len};
				int sp = ot.u8();
				ot.skip(3);
				int ct = ot.u8();
				field* f = ((duel*)pd)->game_field;
				bool allowed = sp < 0 || sp > 3;
				if (!allowed)
					for (card* hc : f->player[sp].list_hand)
						if (hc->is_affected_by_effect(EFFECT_ADD_EXTRA_TRIBUTE) || hc->get_code() == 10000080)
							allowed = true;
				for (int i = 0; i < ct && !ot.bad && !allowed; ++i) {
					ot.u32();
					int cc = ot.u8(), cl = ot.u8(), cs = ot.u8();
					ot.skip(1);
					if (cc == sp || cl != LOCATION_MZONE || cc < 0 || cc > 3 || cs > 6)
						continue;
					++ss_tribute_checks;
					card* pc = f->player[cc].list_mzone[cs];
					if (pc && (pc->is_affected_by_effect(EFFECT_EXTRA_RELEASE) || pc->is_affected_by_effect(EFFECT_EXTRA_RELEASE_SUM)))
						continue;
					uint8_t ps[4], qs[4];
					int n = f->zone_aliases((uint8_t)cc, LOCATION_MZONE, (uint8_t)cs, ps, qs);
					bool main_zone = false;
					for (int k = 0; k < n; ++k)
						if (ps[k] == sp && qs[k] >= 1 && qs[k] <= 3)
							main_zone = true;
					if (!main_zone)
						ss_bug("tribute-outside-main-zones");
				}
			}
			// fall through
		case MSG_SELECT_CHAIN:
		case MSG_SELECT_PLACE:
		case MSG_SELECT_DISFIELD:
		case MSG_SELECT_POSITION:
		case MSG_SELECT_COUNTER:
		case MSG_SELECT_SUM:
		case MSG_SORT_CARD:
		case MSG_SELECT_UNSELECT_CARD:
		case MSG_ROCK_PAPER_SCISSORS:
		case MSG_ANNOUNCE_RACE:
		case MSG_ANNOUNCE_ATTRIB:
		case MSG_ANNOUNCE_CARD:
		case MSG_ANNOUNCE_NUMBER:
		selection: {
			// A selection is always the last message before the engine waits.
			last_select.assign(start, msgbuf + len);
			retry_streak = 0;
			++res.responses;
			if (!respond(last_select.data(), last_select.size())) {
				char note[96];
				std::snprintf(note, sizeof note, "could not read selection message %d", type);
				res.note = note;
				res.outcome = 4;
				return -1;
			}
			return 0;
		}
		case MSG_CONFIRM_DECKTOP:
		case MSG_CONFIRM_CARDS:
		case MSG_CONFIRM_EXTRATOP:
			r.u8(); count = r.u8(); r.skip(count * 7); break;
		case MSG_SHUFFLE_DECK: r.skip(1); break;
		case MSG_SHUFFLE_HAND:
		case MSG_SHUFFLE_EXTRA:
			r.u8(); count = r.u8(); r.skip(count * 4); break;
		case MSG_SWAP_GRAVE_DECK: r.skip(1); break;
		case MSG_SHUFFLE_SET_CARD: r.u8(); count = r.u8(); r.skip(count * 8); break;
		case MSG_REVERSE_DECK: break;
		case MSG_DECK_TOP: r.skip(6); break;
		case MSG_NEW_TURN: {
			end_turn_summons();
			turn_drew = false;
			int prev_turn_player = turn_player;
			turn_player = r.u8();
			++res.turns;
			actions_this_turn = attacks_this_turn = chains_this_turn = 0;
			if (three && ((res.turns == 1 && turn_player != 0) || (res.turns > 1 && turn_player != next_in_duel(prev_turn_player))))
				three_bug("turn-order");
			if (five) {
				// five turns a side: turns 1-5 one team, 6-10 the other, and so on
				if (first_team < 0)
					first_team = turn_player;
				int expect = (((res.turns - 1) / 5) % 2 == 0) ? first_team : 1 - first_team;
				if (turn_player != expect)
					five_bug("turn-order");
			}
			log("=== TURN %d (player %d)\n", res.turns, turn_player);
			break;
		}
		case MSG_NEW_PHASE: { uint16_t ph = r.u16(); phase = ph; log("phase %x\n", ph); break; }
		case MSG_MOVE: {
			uint32_t move_code = r.u32();
			int pc = r.u8(), pl = r.u8(); r.skip(2);
			int cc = r.u8(), cl = r.u8(), cs = r.u8(); r.skip(1);
			uint32_t move_reason = r.u32();
			// a monster from the hand sent to the GY by the rules: a summon that found no free
			// zone (with split zones, a Tribute that didn't free the summoner's own zone); not the
			// End Phase discards down to the hand size limit (REASON_DISCARD)
			if (five && pl == 0x02 && cl == 0x10 && (move_reason & 0x400) && !(move_reason & 0x4000)) {
				log("summon-lost: %u (reason %x)\n", move_code, move_reason);
				five_bug("summon-lost");
			}
			// a card placed in a Monster or Spell/Trap Zone (not the Field Zone) from off the
			// field: in the playing member's column, or the opponent's playing member's (mirrored)
			if (five && !(pl & 0x0c) && (cl == 0x04 || (cl == 0x08 && cs < 5)) && cc < 2) {
				int col = zone_col(cl, cs);
				++five_place_checks;
				if (col != 4 - member[cc] && col != member[1 - cc])
					five_bug(cl == 0x04 ? "monster-column" : "spell-column");
			}
			(void)pc;
			break;
		}
		case MSG_POS_CHANGE: r.skip(9); break;
		case MSG_SET: {
			r.skip(4);
			int sc = r.u8(), sl = r.u8(); r.skip(2);
			if (sl == 0x04 && sc == turn_player)	// a monster Normal Set
				++normal_summons;
			break;
		}
		case MSG_SWAP: r.skip(16); break;
		case MSG_FIELD_DISABLED: r.skip(4); break;
		case MSG_SUMMONING: case MSG_SPSUMMONING: case MSG_FLIPSUMMONING: {
			uint32_t code = r.u32();
			int smc = r.u8(); int sml = r.u8(); int sms = r.u8(); r.skip(1);
			if (three && type == MSG_SPSUMMONING && smc >= 0 && smc < 6 && sml == LOCATION_MZONE && sms < 7) {
				card* sc = ((duel*)pd)->game_field->player[smc].list_mzone[sms];
				if (sc && (sc->summon_info & 0xff000000U) == SUMMON_TYPE_PENDULUM)
					++three_pend[smc % 3];
			}
			if (type == MSG_SUMMONING && smc == turn_player)
				++normal_summons;
			log("summoning %u (msg %d)\n", code, type);
			break;
		}
		case MSG_SUMMONED: case MSG_SPSUMMONED: case MSG_FLIPSUMMONED: break;
		case MSG_CHAINING: {
			uint32_t code = r.u32();
			r.skip(12);
			activated.insert(code);
			last_chain_code = code;
			if (three) {
				// effects on hands and Decks (CATEGORY_DECKDES, _HANDES): how many are aimed at the player across
				field* f = ((duel*)pd)->game_field;
				if (!f->core.current_chain.empty()) {
					const chain& ch = f->core.current_chain.back();
					if (ch.triggering_effect && (ch.triggering_effect->category & (0x40 | 0x80)) && ch.triggering_player < 6) {
						++three_private;
						if (ch.opponent == 5 - ch.triggering_player)
							++three_across;
						else if (std::getenv("HARNESS_ACROSS"))
							std::fprintf(stderr, "NOTACROSS %u p%d opp%d\n", code, ch.triggering_player, ch.opponent);
					}
				}
			}
			log("chaining %u\n", code);
			break;
		}
		case MSG_CHAINED: case MSG_CHAIN_SOLVING: case MSG_CHAIN_SOLVED:
			if (type == MSG_CHAINED && equip_pending) {
				++equip_bad;
				equip_pending = false;
			}
		case MSG_CHAIN_NEGATED: case MSG_CHAIN_DISABLED:
			r.skip(1); break;
		case MSG_CHAIN_END: break;
		case MSG_RANDOM_SELECTED: r.u8(); count = r.u8(); r.skip(count * 4); break;
		case MSG_BECOME_TARGET: count = r.u8(); r.skip(count * 4); break;
		case MSG_DRAW: {
			int dp = r.u8(); count = r.u8(); r.skip(count * 4);
			// the turn player's normal draw: the first draw of their Draw Phase
			if (three && phase == 0x01 && dp == turn_player && !turn_drew) {
				turn_drew = true;
				int bonus = teammates_out(dp) >= 1 ? 1 : 0;
				bool ok = count == g_opt.draw_count + bonus;
				if (!ok)
					log("draw-phase draw: player %d drew %d\n", dp, count);
				if (bonus)
					++(ok ? three_bonus_ok : three_bonus_bad);
				else
					++(ok ? three_draw_ok : three_draw_bad);
			}
			if (solo >= 0 && phase == 0x01 && dp == turn_player && !turn_drew) {
				turn_drew = true;
				bool ok = count == g_opt.draw_count + (dp == solo ? 1 : 0);
				if (!ok)
					log("draw-phase draw: player %d drew %d\n", dp, count);
				if (dp == solo)
					++(ok ? solo_draw_ok : solo_draw_bad);
				else
					++(ok ? other_draw_ok : other_draw_bad);
			}
			break;
		}
		case MSG_DAMAGE: case MSG_RECOVER: case MSG_LPUPDATE: case MSG_PAY_LPCOST: r.skip(5); break;
		case MSG_EQUIP: case MSG_CARD_TARGET: case MSG_CANCEL_TARGET: r.skip(8); break;
		case MSG_ADD_COUNTER: case MSG_REMOVE_COUNTER: r.skip(7); break;
		case MSG_ATTACK: {
			bool declared = declaring_attack;	// false: a card effect moved an attack (it may go anywhere)
			declaring_attack = false;
			bool chosen = attack_chosen;
			attack_chosen = false;
			int ac = r.u8(); int al = r.u8(); int as = r.u8(); r.skip(1);
			int tc = r.u8(); int tl = r.u8(); int ts = r.u8(); r.skip(1);
			log("ATTACK %d/%d/%d -> %d/%d/%d\n", ac, al, as, tc, tl, ts);
			if (five && res.turns <= 10)
				five_bug("early-attack");
			if (three && chosen) {
				++three_attack_checks;
				if (res.turns <= 6)
					three_bug("early-attack");
				if (ac != turn_player)
					three_bug("attacker-not-turn-player");
				if (!opponents(ac, tc))
					three_bug(tl ? "attack-teammate-monster" : "attack-teammate");
				if (!tl) {
					++three_direct;
					field* f = ((duel*)pd)->game_field;
					card* atk = f->player[ac].list_mzone[as];
					bool anyone = f->core.attack_player || (atk && atk->is_affected_by_effect(EFFECT_DIRECT_ATTACK));
					if (!anyone && !three_open(tc)) {
						log("direct-not-open: %d/%d -> player %d\n", ac, as, tc);
						if (g_opt.verbose)
							for (int p = 0; p < 6; ++p) {
								std::fprintf(stderr, "  p%d%s mzone:", p, in_duel[p] ? "" : " (out)");
								for (int s = 0; s < 7; ++s)
									std::fprintf(stderr, " %u", f->player[p].list_mzone[s] ? f->player[p].list_mzone[s]->data.code : 0);
								std::fprintf(stderr, "\n");
							}
						three_bug("direct-not-open");
					}
				}
			}
			// a direct attack on a teammate is never allowed; a monster target is checked when
			// it's chosen (MSG_SELECT_CARD after hint 549), since card effects may move an attack
			// onto any monster (Attack Guidance Armor)
			if (has_teams && !tl && !opponents(ac, tc))
				team_bug("attack-direct");
			if (speed && al == 0x04 && declared) {
				++ss_attack_checks;
				uint32_t allowed = ss_attack_players(ac, as);
				if (!allowed)
					ss_bug("attacker-zone");
				else if (!(allowed & (1u << tc)))
					ss_bug(tl ? "attack-target-zone" : "attack-direct-zone");
			}
			break;
		}
		case MSG_BATTLE: r.skip(26); break;
		case MSG_ATTACK_DISABLED: case MSG_DAMAGE_STEP_START: case MSG_DAMAGE_STEP_END: break;
		case MSG_MISSED_EFFECT: r.skip(8); break;
		case MSG_TOSS_COIN: case MSG_TOSS_DICE: r.u8(); count = r.u8(); r.skip(count); break;
		case MSG_HAND_RES: r.skip(1); break;
		case MSG_CARD_HINT: r.skip(9); break;
		case MSG_PLAYER_HINT: r.skip(6); break;
		case MSG_MATCH_KILL: r.skip(4); break;
		case MSG_TAG_SWAP: {
			int sw = r.u8();
			if (five && sw >= 0 && sw < 2)
				member[sw] = (member[sw] + 1) % 5;
			r.u8();
			int ecount = r.u8();
			r.u8();
			int hcount = r.u8();
			r.skip(4 + hcount * 4 + ecount * 4);
			break;
		}
		default: {
			char note[64];
			std::snprintf(note, sizeof note, "unknown message %d", type);
			res.note = note;
			res.outcome = 4;
			return -1;
		}
		}
		if (r.bad) {
			char note[64];
			std::snprintf(note, sizeof note, "message %d ran past the buffer", type);
			res.note = note;
			res.outcome = 4;
			return -1;
		}
	}
	return 0;
}

bool Duel::respond(const uint8_t* msg, size_t len) {
	Reader r{msg, msg + len};
	uint8_t type = r.u8();
	int player = r.u8();
	log("select %d (player %d)\n", type, player);
	switch (type) {
	case MSG_SELECT_BATTLECMD: {
		attack_chosen = false;
		int nchain = r.u8();
		check_stats_hints(nchain);
		r.skip(nchain * 11);
		int natk = r.u8();
		std::vector<int> atk_col(natk > 0 ? natk : 0);
		for (int i = 0; i < natk && !r.bad; ++i) {
			r.u32(); r.u8(); int l = r.u8(); int sq = r.u8(); r.u8();
			atk_col[i] = zone_col(l, sq);
		}
		int can_m2 = r.u8();
		int can_ep = r.u8();
		if (r.bad) return false;
		if (nchain && chance(0.08) && chains_this_turn < 40) {
			++chains_this_turn;
			respond_i((rnd(nchain) << 16) | 0);
		} else if (natk && attacks_this_turn < 12 && chance(0.8)) {
			++attacks_this_turn;
			declaring_attack = attack_chosen = true;
			int pick = rnd(natk);
			attacker_col = atk_col[pick];
			respond_i((pick << 16) | 1);
		} else if (can_m2 && chance(0.6)) {
			respond_i(2);
		} else if (can_ep) {
			respond_i(3);
		} else if (can_m2) {
			respond_i(2);
		} else if (natk) {
			declaring_attack = attack_chosen = true;
			int pick = rnd(natk);
			attacker_col = atk_col[pick];
			respond_i((pick << 16) | 1);
		} else {
			respond_i((rnd(nchain) << 16) | 0);
		}
		return true;
	}
	case MSG_SELECT_IDLECMD: {
		stats_hints.clear();	// (not checked: the activatable effects come last in the message)
		int n[6];
		for (int i = 0; i < 5; ++i) {
			n[i] = r.u8();
			r.skip(n[i] * 7);
		}
		n[5] = r.u8();
		r.skip(n[5] * 11);
		int can_bp = r.u8();
		int can_ep = r.u8();
		r.u8();
		if (r.bad) return false;
		// type: 0 summon, 1 special summon, 2 change position, 3 set monster, 4 set spell/trap, 5 activate
		static const double weight[6] = {3, 3, 0.3, 1, 2, 3};
		double total = 0;
		if (actions_this_turn < 40)
			for (int i = 0; i < 6; ++i) total += weight[i] * n[i];
		double stop = (can_bp || can_ep) ? 2.0 + actions_this_turn * 0.5 : 0;
		double x = std::uniform_real_distribution<double>(0, total + stop)(rng);
		if (total > 0 && x < total) {
			for (int i = 0; i < 6; ++i) {
				double w = weight[i] * n[i];
				if (x < w || i == 5) {
					if (n[i] == 0) continue;
					++actions_this_turn;
					respond_i((rnd(n[i]) << 16) | i);
					return true;
				}
				x -= w;
			}
		}
		if (can_bp && chance(0.85))
			respond_i(6);
		else if (can_ep)
			respond_i(7);
		else if (can_bp)
			respond_i(6);
		else {
			for (int i = 0; i < 6; ++i)
				if (n[i]) {
					respond_i((rnd(n[i]) << 16) | i);
					return true;
				}
			return false;
		}
		return true;
	}
	case MSG_SELECT_EFFECTYN:
		respond_i(chance(0.75) ? 1 : 0);
		return true;
	case MSG_SELECT_YESNO:
		respond_i(chance(0.6) ? 1 : 0);
		return true;
	case MSG_SELECT_OPTION: {
		int c = r.u8();
		if (r.bad || c == 0) return false;
		respond_i(rnd(c));
		return true;
	}
	case MSG_SELECT_CARD: {
		int cancelable = r.u8();
		int mn = r.u8();
		int mx = r.u8();
		int c = r.u8();
		if (g_opt.verbose) {
			const uint8_t* q = r.p;
			for (int i = 0; i < c && q + 8 <= r.end; ++i, q += 8) {
				uint32_t code; std::memcpy(&code, q, 4);
				std::fprintf(stderr, "    card %u (p%d loc %d seq %d)\n", code, q[4], q[5], q[6]);
			}
		}
		r.skip(c * 8);
		if (r.bad) return false;
		if (cancelable && (chance(0.05) || c == 0)) {
			respond_i(-1);
			return true;
		}
		int k = (mx > mn && chance(0.5)) ? mn + rnd(mx - mn + 1) : mn;
		auto idx = pick_indices(c, k);
		std::vector<uint8_t> b{(uint8_t)idx.size()};
		for (int i : idx) b.push_back((uint8_t)i);
		respond_b(b);
		return true;
	}
	case MSG_SELECT_UNSELECT_CARD: {
		int finishable = r.u8();
		int cancelable = r.u8();
		r.u8();
		r.u8();
		int c1 = r.u8();
		r.skip(c1 * 8);
		int c2 = r.u8();
		r.skip(c2 * 8);
		if (r.bad) return false;
		if ((finishable || cancelable) && (c1 == 0 || (finishable && chance(0.3)) || (!finishable && chance(0.05)))) {
			respond_i(-1);
			return true;
		}
		int pick = c1 ? rnd(c1) : c1 + rnd(c2);
		if (c1 + c2 == 0) return false;
		respond_b({1, (uint8_t)pick});
		return true;
	}
	case MSG_SELECT_CHAIN: {
		int c = r.u8();
		check_stats_hints(c);
		r.u8();
		int forced = r.u8();
		r.skip(8 + c * 13);
		if (r.bad) return false;
		if (c && (forced || (chains_this_turn < 60 && chance(0.35)))) {
			++chains_this_turn;
			respond_i(rnd(c));
		} else
			respond_i(-1);
		return true;
	}
	case MSG_SELECT_PLACE:
	case MSG_SELECT_DISFIELD: {
		int c = r.u8();
		uint32_t flag = r.u32();
		if (r.bad) return false;
		uint32_t usable = ~flag & 0x7f7f7f7f;   // monster zones 0-6 and spell/trap zones 0-7, both sides
		std::vector<int> bits;
		for (int i = 0; i < 32; ++i) if (usable & (1u << i)) bits.push_back(i);
		std::shuffle(bits.begin(), bits.end(), rng);
		int want = std::max(1, c);
		std::vector<uint8_t> b;
		for (int i = 0; i < want; ++i) {
			int bit = bits.empty() ? 0 : bits[i % bits.size()];
			int p = (bit >= 16) ? next_in_duel(player) : player;
			int rel = bit % 16;
			int loc = rel >= 8 ? LOCATION_SZONE : LOCATION_MZONE;
			b.push_back((uint8_t)p);
			b.push_back((uint8_t)loc);
			b.push_back((uint8_t)(rel % 8));
		}
		respond_b(b);
		return true;
	}
	case MSG_SELECT_POSITION: {
		r.u32();
		int pos = r.u8();
		if (r.bad) return false;
		respond_i((int)pick_bits(pos & 0xf, 1));
		return true;
	}
	case MSG_SELECT_TRIBUTE: {
		int cancelable = r.u8();
		int mn = r.u8();
		int mx = r.u8();
		int c = r.u8();
		std::vector<int> param(c);
		for (int i = 0; i < c; ++i) {
			r.skip(7);
			param[i] = r.u8();
		}
		if (r.bad) return false;
		if (cancelable && chance(0.05)) {
			respond_i(-1);
			return true;
		}
		for (int attempt = 0; attempt < 20; ++attempt) {
			auto idx = pick_indices(c, c);
			std::vector<uint8_t> b{0};
			int sum = 0;
			for (int i : idx) {
				if (sum >= mn) break;
				b.push_back((uint8_t)i);
				sum += param[i];
			}
			b[0] = (uint8_t)(b.size() - 1);
			if (sum >= mn && b[0] <= mx) {
				respond_b(b);
				return true;
			}
		}
		if (cancelable) { respond_i(-1); return true; }
		respond_b({0});
		return true;
	}
	case MSG_SELECT_COUNTER: {
		r.u16();
		int need = r.u16();
		int c = r.u8();
		std::vector<int> have(c);
		for (int i = 0; i < c; ++i) {
			r.skip(7);
			have[i] = r.u16();
		}
		if (r.bad) return false;
		std::vector<int> take(c, 0);
		int left = need;
		for (int guard = 0; left > 0 && guard < 10000; ++guard) {
			int i = rnd(c);
			if (take[i] < have[i]) { ++take[i]; --left; }
		}
		std::vector<uint8_t> b;
		for (int i = 0; i < c; ++i) {
			b.push_back((uint8_t)(take[i] & 0xff));
			b.push_back((uint8_t)(take[i] >> 8));
		}
		respond_b(b);
		return true;
	}
	case MSG_SELECT_SUM:
		r.p = msg + 1;
		return respond_sum(r);
	case MSG_SORT_CARD:
		respond_i(-1);
		return true;
	case MSG_ROCK_PAPER_SCISSORS:
		respond_i(1 + rnd(3));
		return true;
	case MSG_ANNOUNCE_RACE:
	case MSG_ANNOUNCE_ATTRIB: {
		int c = r.u8();
		uint32_t avail = r.u32();
		if (r.bad) return false;
		avail &= type == MSG_ANNOUNCE_ATTRIB ? 0x7fu : ((1u << RACES_COUNT) - 1);
		respond_i((int)pick_bits(avail, c));
		return true;
	}
	case MSG_ANNOUNCE_CARD: {
		int c = r.u8();
		std::vector<uint32_t> ops(c);
		for (int i = 0; i < c; ++i) ops[i] = r.u32();
		if (r.bad) return false;
		std::vector<uint32_t> ok;
		for (auto code : g_codes)
			if (is_declarable(g_cards[code], ops)) ok.push_back(code);
		if (ok.empty()) {
			res.note = "no card can be declared";
			respond_i((int)g_codes[rnd((int)g_codes.size())]);
			return true;
		}
		respond_i((int)ok[rnd((int)ok.size())]);
		return true;
	}
	case MSG_ANNOUNCE_NUMBER: {
		int c = r.u8();
		if (r.bad || c == 0) return false;
		respond_i(rnd(c));
		return true;
	}
	}
	return false;
}

// Select cards whose levels (or other values) add up to a target, as the engine checks it.
bool Duel::respond_sum(Reader& r) {
	int mode = r.u8();   // 0: exactly the target, 1: at least the target (rituals)
	r.u8();
	int32_t acc = (int32_t)r.u32();
	int mn = r.u8();
	int mx = r.u8();
	int mc = r.u8();
	std::vector<uint32_t> must(mc);
	for (int i = 0; i < mc; ++i) { r.skip(7); must[i] = r.u32(); }
	int c = r.u8();
	std::vector<uint32_t> param(c);
	for (int i = 0; i < c; ++i) { r.skip(7); param[i] = r.u32(); }
	if (r.bad) return false;

	auto exact_ok = [&](const std::vector<uint32_t>& ops) {
		// Same as select_sum_check1 in the engine.
		std::function<bool(int, int32_t, int32_t)> chk = [&](int index, int32_t a, int32_t opmin) -> bool {
			int size = (int)ops.size();
			if (a == 0 || index == size) return false;
			int32_t o1 = ops[index] & 0xffff;
			int32_t o2 = ops[index] >> 16;
			if (index == size - 1)
				return (a == o1 && a + opmin > o1) || (o2 && a == o2 && a + opmin > o2);
			return (a > o1 && chk(index + 1, a - o1, std::min(o1, opmin)))
				|| (o2 > 0 && a > o2 && chk(index + 1, a - o2, std::min(o2, opmin)));
		};
		return chk(0, acc, 0xffff);
	};
	auto atleast_ok = [&](const std::vector<uint32_t>& ops) {
		int32_t sum = 0, most = 0, least = 0x7fffffff;
		for (auto op : ops) {
			int32_t o1 = op & 0xffff, o2 = op >> 16;
			int32_t ms = (o2 && o2 < o1) ? o2 : o1;
			sum += ms;
			most += std::max(o1, o2);
			least = std::min(least, ms);
		}
		return !ops.empty() && most >= acc && sum - least < acc;
	};
	int lo = mode == 0 ? mn : 0, hi = mode == 0 ? mx : c;
	for (int attempt = 0; attempt < 400; ++attempt) {
		auto order = pick_indices(c, c);
		std::vector<uint32_t> ops(must);
		std::vector<int> chosen;
		for (int i : order) {
			if ((int)chosen.size() >= hi) break;
			ops.push_back(param[i]);
			chosen.push_back(i);
			bool good = (int)chosen.size() >= lo && (mode == 0 ? exact_ok(ops) : atleast_ok(ops));
			if (good) {
				std::vector<uint8_t> b{(uint8_t)(mc + chosen.size())};
				for (int k = 0; k < mc; ++k) b.push_back(0);
				for (int k : chosen) b.push_back((uint8_t)k);
				respond_b(b);
				return true;
			}
		}
	}
	// Nothing found by random tries: send an empty answer and let the engine say retry.
	respond_b({(uint8_t)mc});
	return true;
}

// ---------------------------------------------------------------- driver

static bool parse_deck_line(const std::string& line, std::vector<Deck>& decks) {
	decks.clear();
	size_t start = 0;
	while (start <= line.size()) {
		size_t bar = line.find('|', start);
		std::string part = line.substr(start, bar == std::string::npos ? std::string::npos : bar - start);
		Deck d;
		size_t semi = part.find(';');
		auto read = [](const std::string& s, std::vector<uint32_t>& out) {
			char* p = const_cast<char*>(s.c_str());
			while (*p) {
				char* e;
				unsigned long v = std::strtoul(p, &e, 10);
				if (e == p) { ++p; continue; }
				out.push_back((uint32_t)v);
				p = e;
			}
		};
		read(part.substr(0, semi), d.main);
		if (semi != std::string::npos)
			read(part.substr(semi + 1), d.extra);
		decks.push_back(d);
		if (bar == std::string::npos) break;
		start = bar + 1;
	}
	return !decks.empty();
}

static void run_child(int id, uint32_t seed, const std::vector<Deck>& decks, const std::string& path) {
	alarm(g_opt.timeout);
	set_card_reader(harness_card_reader);
	set_message_handler(harness_message_handler);
	Duel duel(seed, decks);
	DuelResult res = duel.run();
	if (!g_opt.replay_dir.empty() && !duel.replay.empty()) {
		std::string name = g_opt.replay_dir + "/duel_" + std::to_string(id) + ".yrp";
		if (FILE* fp = std::fopen(name.c_str(), "wb")) {
			std::fwrite(duel.replay.data(), 1, duel.replay.size(), fp);
			std::fclose(fp);
		}
	}
	std::string out;
	char line[512];
	std::snprintf(line, sizeof line, "R %d %u %d %d %d %d %d %d %016llx %s\n", id, seed, res.outcome, res.winner, res.win_reason,
	              res.turns, res.responses, res.retries, (unsigned long long)res.hash, res.note.c_str());
	out += line;
	for (auto& l : g_engine_log) {
		std::string one = l;
		for (auto& ch : one) if (ch == '\n') ch = ' ';
		out += one + "\n";
	}
	FILE* fp = std::fopen(path.c_str(), "w");
	if (fp) {
		std::fputs(out.c_str(), fp);
		std::fclose(fp);
	}
	_exit(0);
}

// ---------------------------------------------------------------- network bot

// -net: plays one duel in a game's host (two-player, tag or free-for-all room) as a bot that
// answers at random, to test the host's side of the game:
//   harness CARDS_CDB DECK_FILE -net HOST PORT NAME LINE INDEX [-seed N] [-save FILE] [-v]
// It plays deck INDEX of line LINE of DECK_FILE, and with -save writes the replay the host
// sends at the end to FILE. It prints one line at the end:
//   NETBOT name seat turns responses retries winner outcome
// (outcome: 0 duel finished, 1 server error, 2 connection lost, 3 stuck retrying).
namespace net {
enum : uint8_t {
	CTOS_RESPONSE = 0x1, CTOS_UPDATE_DECK = 0x2, CTOS_HAND_RESULT = 0x3, CTOS_TP_RESULT = 0x4,
	CTOS_PLAYER_INFO = 0x10, CTOS_JOIN_GAME = 0x12, CTOS_TIME_CONFIRM = 0x15, CTOS_HS_READY = 0x22,
	STOC_GAME_MSG = 0x1, STOC_ERROR_MSG = 0x2, STOC_SELECT_HAND = 0x3, STOC_SELECT_TP = 0x4,
	STOC_CHANGE_SIDE = 0x7, STOC_JOIN_GAME = 0x12, STOC_TYPE_CHANGE = 0x13, STOC_DUEL_START = 0x15,
	STOC_DUEL_END = 0x16, STOC_REPLAY = 0x17, STOC_TIME_LIMIT = 0x18,
	MSG_WAITING_NET = 3, MSG_START_NET = 4,
};
constexpr uint16_t PRO_VERSION = 0x133D;
}

static int run_netbot(const std::string& host, int port, const std::string& name, const Deck& deck,
                      uint32_t seed, const std::string& save) {
	using namespace net;
	addrinfo hints{}, *ai_list = nullptr;
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &ai_list) != 0 || !ai_list) {
		std::fprintf(stderr, "netbot %s: can't resolve %s\n", name.c_str(), host.c_str());
		return 2;
	}
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0 || connect(fd, ai_list->ai_addr, ai_list->ai_addrlen) != 0) {
		std::fprintf(stderr, "netbot %s: can't connect to %s:%d\n", name.c_str(), host.c_str(), port);
		freeaddrinfo(ai_list);
		return 2;
	}
	freeaddrinfo(ai_list);
	int one = 1;
	setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
	timeval tv{ g_opt.timeout, 0 };
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

	auto send_all = [&](const uint8_t* p, size_t n) {
		while (n > 0) {
			ssize_t k = ::send(fd, p, n, MSG_NOSIGNAL);
			if (k <= 0) return false;
			p += k;
			n -= (size_t)k;
		}
		return true;
	};
	auto send_pkt = [&](uint8_t proto, const void* data, size_t len) {
		std::vector<uint8_t> b(3 + len);
		uint16_t l = (uint16_t)(1 + len);
		std::memcpy(b.data(), &l, 2);
		b[2] = proto;
		if (len) std::memcpy(b.data() + 3, data, len);
		return send_all(b.data(), b.size());
	};
	auto recv_all = [&](uint8_t* p, size_t n) {
		while (n > 0) {
			ssize_t k = ::recv(fd, p, n, 0);
			if (k <= 0) return false;
			p += k;
			n -= (size_t)k;
		}
		return true;
	};

	uint16_t wname[20]{};
	for (size_t i = 0; i < name.size() && i < 19; ++i) wname[i] = (uint16_t)(uint8_t)name[i];
	send_pkt(CTOS_PLAYER_INFO, wname, sizeof wname);
	struct { uint16_t version; uint16_t pad; uint32_t gameid; uint16_t pass[20]; } join{ PRO_VERSION, 0, 0, {} };
	send_pkt(CTOS_JOIN_GAME, &join, sizeof join);
	auto send_deck = [&]() {
		std::vector<int32_t> b;
		b.push_back((int32_t)(deck.main.size() + deck.extra.size()));
		b.push_back(0);
		for (auto c : deck.main) b.push_back((int32_t)c);
		for (auto c : deck.extra) b.push_back((int32_t)c);
		send_pkt(CTOS_UPDATE_DECK, b.data(), b.size() * 4);
	};

	Duel ai(seed, { deck });
	std::mt19937 rng(seed ^ 0x9e3779b9u);
	std::vector<uint8_t> last_select, out, data;
	int seat = -1, turns = 0, responses = 0, retries = 0, retry_streak = 0, winner = -1, outcome = 2;
	bool started = false;
	for (;;) {
		uint8_t lenbuf[2];
		if (!recv_all(lenbuf, 2)) break;
		uint16_t len;
		std::memcpy(&len, lenbuf, 2);
		if (len == 0) continue;
		data.resize(len);
		if (!recv_all(data.data(), len)) break;
		uint8_t proto = data[0];
		const uint8_t* d = data.data() + 1;
		size_t dl = len - 1;
		switch (proto) {
		case STOC_JOIN_GAME: {
			int mode = dl > 5 ? d[5] : 0;	// HostInfo: lflist (4), rule, mode, ...
			ai.set_players(mode == 3 ? 4 : mode == 5 ? 6 : 2);	// free-for-all 4, three-a-side 6
			send_deck();
			send_pkt(CTOS_HS_READY, nullptr, 0);
			break;
		}
		case STOC_ERROR_MSG:
			std::fprintf(stderr, "netbot %s: error from host (msg %d, code %u)\n", name.c_str(), dl > 0 ? d[0] : -1,
			             dl >= 8 ? (unsigned)(d[4] | d[5] << 8 | d[6] << 16 | (unsigned)d[7] << 24) : 0u);
			outcome = 1;
			close(fd);
			std::printf("NETBOT %s %d %d %d %d %d %d\n", name.c_str(), seat, turns, responses, retries, winner, outcome);
			return 1;
		case STOC_SELECT_HAND: {
			uint8_t r = (uint8_t)(1 + rng() % 3);
			send_pkt(CTOS_HAND_RESULT, &r, 1);
			break;
		}
		case STOC_SELECT_TP: {
			uint8_t r = (uint8_t)(rng() % 2);
			send_pkt(CTOS_TP_RESULT, &r, 1);
			break;
		}
		case STOC_CHANGE_SIDE:
			send_deck();
			break;
		case STOC_TIME_LIMIT:
			send_pkt(CTOS_TIME_CONFIRM, nullptr, 0);
			break;
		case STOC_DUEL_START:
			started = true;
			break;
		case STOC_REPLAY:
			if (!save.empty())
				if (FILE* fp = std::fopen(save.c_str(), "wb")) {
					std::fwrite(d, 1, dl, fp);
					std::fclose(fp);
				}
			break;
		case STOC_GAME_MSG: {
			if (dl == 0) break;
			uint8_t type = d[0];
			if (type == MSG_START_NET) {
				seat = dl > 1 ? (d[1] & 0xf) : -1;
				if (g_opt.verbose) std::fprintf(stderr, "netbot %s: seat %d\n", name.c_str(), seat);
			} else if (type == MSG_NEW_TURN) {
				++turns;
				ai.new_turn(dl > 1 ? d[1] : 0);
			} else if (type == MSG_PLAYER_OUT) {
				ai.player_out(dl > 1 ? d[1] : -1);
			} else if (type == MSG_WIN) {
				winner = dl > 1 ? d[1] : -1;
			} else if (type == MSG_HINT && dl >= 7 && (d[1] == 20 || d[1] == 23) && std::getenv("HARNESS_EQUIPLOG")) {
				// the bots' chain/equip hints as the host passes them on (HINT_BOT_CHAIN, HINT_BOT_EQUIP)
				uint32_t hd = d[3] | d[4] << 8 | d[5] << 16 | (uint32_t)d[6] << 24;
				if (d[1] == 23 || (hd & 0x8))
					std::printf("NETHINT %s %d %u\n", name.c_str(), d[1], hd);
			} else if ((type == MSG_CHAINING ? dl >= 5 : type == MSG_CHAINED && dl >= 2) && std::getenv("HARNESS_EQUIPLOG")
					&& std::getenv("HARNESS_EQUIPLOG")[0] == '2') {
				std::printf("NETCHAIN %s %s %u\n", name.c_str(), type == MSG_CHAINING ? "chaining" : "chained",
					type == MSG_CHAINING ? (uint32_t)(d[1] | d[2] << 8 | d[3] << 16 | (uint32_t)d[4] << 24) : d[1]);
			} else if (type == MSG_RETRY) {
				++retries;
				if (++retry_streak > 40 || last_select.empty()) {
					std::fprintf(stderr, "netbot %s: stuck retrying message %d\n", name.c_str(), last_select.empty() ? 0 : last_select[0]);
					outcome = 3;
					close(fd);
					std::printf("NETBOT %s %d %d %d %d %d %d\n", name.c_str(), seat, turns, responses, retries, winner, outcome);
					return 3;
				}
				if (ai.answer(last_select.data(), last_select.size(), out))
					send_pkt(CTOS_RESPONSE, out.data(), out.size());
			} else {
				switch (type) {
				case MSG_SELECT_BATTLECMD: case MSG_SELECT_IDLECMD: case MSG_SELECT_EFFECTYN:
				case MSG_SELECT_YESNO: case MSG_SELECT_OPTION: case MSG_SELECT_CARD:
				case MSG_SELECT_CHAIN: case MSG_SELECT_PLACE: case MSG_SELECT_DISFIELD:
				case MSG_SELECT_POSITION: case MSG_SELECT_TRIBUTE: case MSG_SELECT_COUNTER:
				case MSG_SELECT_SUM: case MSG_SORT_CARD: case MSG_SELECT_UNSELECT_CARD:
				case MSG_ROCK_PAPER_SCISSORS: case MSG_ANNOUNCE_RACE: case MSG_ANNOUNCE_ATTRIB:
				case MSG_ANNOUNCE_CARD: case MSG_ANNOUNCE_NUMBER:
					last_select.assign(d, d + dl);
					retry_streak = 0;
					++responses;
					if (!ai.answer(d, dl, out)) {
						std::fprintf(stderr, "netbot %s: could not answer message %d\n", name.c_str(), type);
						out.assign(4, 0);
					}
					send_pkt(CTOS_RESPONSE, out.data(), out.size());
					break;
				default:
					break;
				}
			}
			break;
		}
		case STOC_DUEL_END:
			outcome = 0;
			close(fd);
			std::printf("NETBOT %s %d %d %d %d %d %d\n", name.c_str(), seat, turns, responses, retries, winner, outcome);
			std::fflush(stdout);
			return 0;
		default:
			break;
		}
	}
	close(fd);
	std::printf("NETBOT %s %d %d %d %d %d %d%s\n", name.c_str(), seat, turns, responses, retries, winner, outcome,
	            started ? "" : " (before the duel started)");
	return outcome;
}

static bool read_deck_line(const std::string& file, int index, std::string& out) {
	FILE* fp = std::fopen(file.c_str(), "r");
	if (!fp)
		return false;
	static char buf[1 << 16];
	int i = 0;
	bool found = false;
	while (std::fgets(buf, sizeof buf, fp)) {
		if (i++ == index) {
			out = buf;
			found = true;
			break;
		}
	}
	std::fclose(fp);
	return found;
}

int main(int argc, char** argv) {
	if (argc < 3) {
		std::fprintf(stderr, "usage: harness CARDS_CDB DECK_FILE [first] [count] [jobs] [-v] [-t S] [-turns N]\n");
		return 1;
	}
	std::vector<std::string> pos;
	std::vector<std::string> passed;	// options handed on to each duel's process
	int one = -1;
	std::string one_path;
	std::string net_host, net_name, net_save;
	int net_port = 0, net_line = -1, net_index = 0;
	uint32_t net_seed = 1;
	for (int i = 1; i < argc; ++i) {
		std::string a = argv[i];
		if (a == "-v") { g_opt.verbose = g_opt_verbose_early = true; passed.push_back(a); }
		else if (a == "-t" && i + 1 < argc) { g_opt.timeout = std::atoi(argv[++i]); passed.push_back(a); passed.push_back(argv[i]); }
		else if (a == "-turns" && i + 1 < argc) { g_opt.max_turns = std::atoi(argv[++i]); passed.push_back(a); passed.push_back(argv[i]); }
		else if (a == "-replay" && i + 1 < argc) { g_opt.replay_dir = argv[++i]; passed.push_back(a); passed.push_back(argv[i]); }
		else if (a == "-teams" && i + 1 < argc) { g_opt.teams = argv[++i]; passed.push_back(a); passed.push_back(argv[i]); }
		else if (a == "-speed") { g_opt.speed = true; passed.push_back(a); }
		else if ((a == "-lp" || a == "-hand" || a == "-draw") && i + 1 < argc) {
			int v = std::atoi(argv[++i]);
			(a == "-lp" ? g_opt.start_lp : a == "-hand" ? g_opt.start_hand : g_opt.draw_count) = v;
			passed.push_back(a);
			passed.push_back(argv[i]);
		}
		else if (a == "--one" && i + 2 < argc) { one = std::atoi(argv[++i]); one_path = argv[++i]; }
		else if (a == "-net" && i + 5 < argc) {
			net_host = argv[++i]; net_port = std::atoi(argv[++i]); net_name = argv[++i];
			net_line = std::atoi(argv[++i]); net_index = std::atoi(argv[++i]);
		}
		else if (a == "-seed" && i + 1 < argc) net_seed = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
		else if (a == "-save" && i + 1 < argc) net_save = argv[++i];
		else pos.push_back(a);
	}
	if (net_line >= 0) {
		std::string line;
		if (!read_deck_line(pos[1], net_line, line)) {
			std::fprintf(stderr, "no line %d in %s\n", net_line, pos[1].c_str());
			return 1;
		}
		if (!load_cards(pos[0].c_str())) {
			std::fprintf(stderr, "can't read %s\n", pos[0].c_str());
			return 1;
		}
		std::vector<Deck> decks;
		parse_deck_line(line, decks);
		if (net_index < 0 || net_index >= (int)decks.size()) {
			std::fprintf(stderr, "line %d has no deck %d\n", net_line, net_index);
			return 1;
		}
		return run_netbot(net_host, net_port, net_name, decks[net_index], net_seed, net_save);
	}
	if (one >= 0) {
		// One duel in a fresh process (started below with address randomisation off), so a
		// duel plays out the same way every time, whatever ran before it.
		std::string line;
		if (!read_deck_line(pos[1], one, line))
			return 1;
		if (!load_cards(pos[0].c_str())) {
			std::fprintf(stderr, "can't read %s\n", pos[0].c_str());
			return 1;
		}
		std::vector<Deck> decks;
		parse_deck_line(line, decks);
		run_child(one, 1000003u * (uint32_t)one + 17u, decks, one_path);
		return 0;
	}
	int lines = 0;
	{
		FILE* fp = std::fopen(pos[1].c_str(), "r");
		if (!fp) { std::fprintf(stderr, "can't read %s\n", pos[1].c_str()); return 1; }
		static char buf[1 << 16];
		while (std::fgets(buf, sizeof buf, fp)) ++lines;
		std::fclose(fp);
	}
	int first = pos.size() > 2 ? std::atoi(pos[2].c_str()) : 0;
	int count = pos.size() > 3 ? std::atoi(pos[3].c_str()) : lines - first;
	int jobs = pos.size() > 4 ? std::atoi(pos[4].c_str()) : 1;
	if (g_opt.verbose) jobs = 1;

	struct Running { pid_t pid; int id; std::string path; };
	std::vector<Running> running;
	int next = first, last = std::min(lines, first + count);
	while (next < last || !running.empty()) {
		while (next < last && (int)running.size() < jobs) {
			std::string path = "res/d_" + std::to_string(getpid()) + "_" + std::to_string(next) + ".txt";
			std::vector<std::string> args{ argv[0], pos[0], pos[1], "--one", std::to_string(next), path };
			args.insert(args.end(), passed.begin(), passed.end());
			std::fflush(stdout);
			pid_t pid = fork();
			if (pid == 0) {
				personality(ADDR_NO_RANDOMIZE);
				std::vector<char*> cargs;
				for (auto& a : args) cargs.push_back(const_cast<char*>(a.c_str()));
				cargs.push_back(nullptr);
				execv("/proc/self/exe", cargs.data());
				_exit(127);
			}
			running.push_back({pid, next, path});
			++next;
		}
		// Wait for any child, reading its output.
		int status = 0;
		pid_t done = waitpid(-1, &status, 0);
		for (size_t i = 0; i < running.size(); ++i) {
			if (running[i].pid != done) continue;
			if (WIFSIGNALED(status)) {
				int sig = WTERMSIG(status);
				std::printf("R %d - %s %d\n", running[i].id, sig == SIGALRM ? "HANG" : "CRASH", sig);
			} else if (FILE* fp = std::fopen(running[i].path.c_str(), "r")) {
				char buf[4096];
				size_t n;
				while ((n = std::fread(buf, 1, sizeof buf, fp)) > 0) std::fwrite(buf, 1, n, stdout);
				std::fclose(fp);
			} else {
				std::printf("R %d - NO-RESULT %d\n", running[i].id, WEXITSTATUS(status));
			}
			std::remove(running[i].path.c_str());
			std::fflush(stdout);
			running.erase(running.begin() + i);
			break;
		}
	}
	return 0;
}
