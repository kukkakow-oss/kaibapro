#ifndef CLIENT_FIELD_H
#define CLIENT_FIELD_H

#include "config.h"
#include "../ocgcore/mtrandom.h"
#include <vector>
#include <set>
#include <map>

namespace ygo {

class ClientCard;

struct ChainInfo {
	irr::core::vector3df chain_pos;
	ClientCard* chain_card{ nullptr };
	int code{ 0 };
	int desc{ 0 };
	int controler{ 0 };
	int location{ 0 };
	int sequence{ 0 };
	bool solved{ false };
	std::set<ClientCard*> target;
};

class ClientField: public irr::IEventReceiver {
public:
	// players by side: 0 near, 1 far (four players: 1 left, 2 far, 3 right; three-a-side: local
	// players 0-5, 0-2 the near team's right, centre and left players, 3-5 the far team's)
	static constexpr int MAX_SIDES = 6;
	std::vector<ClientCard*> deck[MAX_SIDES];
	std::vector<ClientCard*> hand[MAX_SIDES];
	std::vector<ClientCard*> mzone[MAX_SIDES];
	std::vector<ClientCard*> szone[MAX_SIDES];
	std::vector<ClientCard*> grave[MAX_SIDES];
	std::vector<ClientCard*> remove[MAX_SIDES];
	std::vector<ClientCard*> extra[MAX_SIDES];
	std::set<ClientCard*> overlay_cards;

	std::vector<ClientCard*> summonable_cards;
	std::vector<ClientCard*> spsummonable_cards;
	std::vector<ClientCard*> msetable_cards;
	std::vector<ClientCard*> ssetable_cards;
	std::vector<ClientCard*> reposable_cards;
	std::vector<ClientCard*> activatable_cards;
	std::vector<ClientCard*> attackable_cards;
	std::vector<ClientCard*> conti_cards;
	std::vector<std::pair<int,int>> activatable_descs;
	std::vector<int> select_options;
	std::vector<int> select_options_index;
	std::vector<ChainInfo> chains;
	int extra_p_count[MAX_SIDES]{};

	size_t selected_option{ 0 };
	ClientCard* attacker{ nullptr };
	ClientCard* attack_target{ nullptr };
	unsigned int disabled_field{ 0 };
	unsigned int selectable_field{ 0 };
	unsigned int selected_field{ 0 };
	int select_min{ 0 };
	int select_max{ 0 };
	int must_select_count{ 0 };
	int select_curval_l{ 0 };
	int select_curval_h{ 0 };
	int select_sumval{ 0 };
	int select_mode{ 0 };
	int select_hint{0};
	bool select_cancelable{false};
	bool select_panalmode{ false };
	bool select_ready{ false };
	int announce_count{ 0 };
	int select_counter_count{ 0 };
	int select_counter_type{ 0 };
	std::vector<ClientCard*> selectable_cards;
	std::vector<ClientCard*> selected_cards;
	std::set<ClientCard*> selectsum_cards;
	std::vector<ClientCard*> selectsum_all;
	std::vector<unsigned int> declare_opcodes;
	std::vector<ClientCard*> display_cards;
	std::vector<int> sort_list;
	std::map<int, int> player_desc_hints[MAX_SIDES];
	bool grave_act[MAX_SIDES]{ false };
	bool remove_act[MAX_SIDES]{ false };
	bool deck_act[MAX_SIDES]{ false };
	bool extra_act[MAX_SIDES]{ false };
	bool pzone_act[MAX_SIDES]{ false };
	bool conti_act{ false };
	bool chain_forced{ false };
	ChainInfo current_chain;
	bool last_chain{ false };
	bool deck_reversed{ false };
	bool conti_selecting{ false };
	bool cant_check_grave{ false };
	bool tag_surrender{ false };
	bool tag_teammate_surrender{ false };
	mt19937 rnd;

	ClientField();
	~ClientField();
	void Clear();
	void Initial(int player, int deckc, int extrac);
	void ResetSequence(std::vector<ClientCard*>& list, bool reset_height);
	ClientCard* GetCard(int controler, int location, int sequence, int sub_seq = 0);
	void AddCard(ClientCard* pcard, int controler, int location, int sequence);
	ClientCard* RemoveCard(int controler, int location, int sequence);
	void UpdateCard(int controler, int location, int sequence, unsigned char* data);
	void UpdateFieldCard(int controler, int location, unsigned char* data);
	void ClearCommandFlag();
	void ClearSelect();
	void ClearChainSelect();
	void ShowSelectCard(bool buttonok = false, bool chain = false);
	void ShowChainCard();
	void ShowLocationCard();
	void ShowSelectOption(int select_hint = 0);
	void ReplaySwap();
	void RotateFour();	// four players: show the next seat at the bottom
	void SwapSix();		// three-a-side: show the other team at the bottom
	void RefreshAllCards();

	// Bot Theater, three-a-side: the two sides of the field as the display shows them, each team's
	// three players together (other duels: the sides themselves). Side() of a local player; a
	// side's card in a Monster or Spell & Trap Zone (whichever teammate's it is); the number of
	// cards in a side's piles (summed over its players); the top card of a side's pile (the last
	// to arrive, for a GY or banished pile).
	static int Side(int local);
	ClientCard* SideM(int side, int sequence) const;
	ClientCard* SideS(int side, int sequence) const;
	size_t SideCount(int side, int location) const;
	int SideExtraP(int side) const;
	ClientCard* SideTop(int side, int location) const;
	unsigned int pile_clock{ 0 };	// three-a-side: counts arrivals in GY and banished piles (ClientCard::pileTime)
	int PileIndex(ClientCard* pcard) const;	// three-a-side: a card's height in its team's pile
	void GetChainLocation(int controler, int location, int sequence, irr::core::vector3df* t);
	void GetCardLocation(ClientCard* pcard, irr::core::vector3df* t, irr::core::vector3df* r, bool setTrans = false);
	// Bot Theater, four players: the field seen from straight above, one grid for all four sides.
	void GetCardLocation4(ClientCard* pcard, irr::core::vector3df* t, irr::core::vector3df* r);
	static void FourGridPoint(int side, float a, float b, float* x, float* y);
	static float FourSideAngle(int side);
	// The four-player camera: straight down from this height, with this view (at distance 1)
	// from left to right and from the middle to the top. Worked out for the window by
	// UpdateFourView, so the field fills the height of the window (see there).
	static constexpr float FOUR_CAMERA_HEIGHT = 20.0f;
	static float four_view_left, four_view_right, four_view_half_height;
	static void UpdateFourView(int width, int height, int panel_right);
	// The layout around the cross, in world units (one grid square is 1.2, a zone 1.1 wide):
	// the cross fills the height of the window; each name box (name over LP) sits beside its
	// corner portrait, towards the nearer side of the window, as tall as the portrait and as
	// wide as the space there allows (four_name_width, between FOUR_NAME_MIN_WIDTH and
	// FOUR_NAME_MAX_WIDTH; worked out by UpdateFourView).
	static constexpr float FOUR_NAME_MIN_WIDTH = 1.3f, FOUR_NAME_MAX_WIDTH = 2.3f, FOUR_NAME_HEIGHT = 1.1f;
	static constexpr float FOUR_NAME_GAP = 0.1f;	// between portrait and name box
	static constexpr float FOUR_CORNER_EDGE = 4 * 1.2f + 0.55f;	// the outer edge of the corner portraits (and of the cross)
	static constexpr float FOUR_HALF_HEIGHT = FOUR_CORNER_EDGE + 0.1f;	// to the window's top and bottom edges
	static constexpr float FOUR_HALF_WIDTH = 6.45f;	// out to the side players' hands
	static constexpr float FOUR_HALF_WIDTH_NAMES = FOUR_CORNER_EDGE + FOUR_NAME_GAP + FOUR_NAME_MIN_WIDTH + 0.05f;	// out past the narrowest name boxes
	static float four_name_width;
	// Speed Square (SPEED_SQUARE.md): the 7x7 field, on the same grid with every row one square
	// further in (Monster Zones a = -1, Extra Monster Zones a = 0, Spell & Trap and Pendulum
	// Zones a = -2, Extra Deck, Deck, Field Zone, GY and banished a = -3, portraits in the corners
	// (-3, -3)). The square fills the height of the window, so the field is drawn bigger than a
	// free-for-all's; the name boxes and speech bubbles keep their free-for-all size on screen
	// (four_ui_scale: their size in world units, for one world unit of a free-for-all).
	static bool Square();
	static float four_ui_scale;
	static constexpr float SQUARE_EDGE = 3 * 1.2f + 0.55f;	// the outer edge of the square (and of its corner portraits)
	static constexpr float SQUARE_HALF_HEIGHT = 4.85f;	// out past the top and bottom players' hands
	static constexpr float SQUARE_HALF_WIDTH_HANDS = 5.1f;	// out past the side players' hands
	static float FourCornerA() { return Square() ? -3.0f : -4.0f; }	// a side's portrait corner: (a, b) = (this, this)
	static float FourEdge() { return Square() ? SQUARE_EDGE : FOUR_CORNER_EDGE; }	// the outer edge of the field
	// Where a side's hand lies (grid squares forward): the top and bottom players' in the
	// middle of their back row (the gap between their Deck and GY), the side players' outside
	// the cross along the edges of the screen. Speed Square: the top and bottom players' hands
	// lie across the outer edge of the square, the side players' just outside it.
	static float FourHandA(int side);
	static float FourHandSpread() { return Square() ? 4.4f : 4.6f; }	// grid squares a hand may spread over
	// The zone of a side at (a, b) of its own frame, rounded to whole squares (location 0: none).
	static void FourZoneAt(int a, int b, int* location, int* sequence);
	// The square (a, b) of a zone in its side's own frame.
	static void FourZonePoint(int location, int sequence, float* a, float* b);
	void GetHoverField4(int x, int y);
	void MoveCard(ClientCard* pcard, int frame);
	void FadeCard(ClientCard* pcard, int alpha, int frame);
	bool ShowSelectSum(bool panelmode);
	bool CheckSelectSum();
	bool CheckSelectTribute();
	bool check_min(const std::set<ClientCard*>& left, std::set<ClientCard*>::const_iterator index, int min, int max);
	bool check_sel_sum_s(const std::set<ClientCard*>& left, int index, int acc);
	void check_sel_sum_t(const std::set<ClientCard*>& left, int acc);
	bool check_sum(std::set<ClientCard*>::const_iterator index, std::set<ClientCard*>::const_iterator end, int acc, int count);
	bool check_sel_sum_trib_s(const std::set<ClientCard*>& left, int index, int acc);
	void check_sel_sum_trib_t(const std::set<ClientCard*>& left, int acc);
	bool check_sum_trib(std::set<ClientCard*>::const_iterator index, std::set<ClientCard*>::const_iterator end, int acc);

	void UpdateDeclarableList();

	irr::gui::IGUIElement* panel{ nullptr };
	std::vector<int> ancard;
	int hovered_controler{ 0 };
	int hovered_location{ 0 };
	size_t hovered_sequence{ 0 };
	int command_controler{ 0 };
	int command_location{ 0 };
	size_t command_sequence{ 0 };
	ClientCard* hovered_card{ nullptr };
	int hovered_player{ 0 };
	ClientCard* clicked_card{ nullptr };
	ClientCard* command_card{ nullptr };
	ClientCard* highlighting_card{ nullptr };
	ClientCard* menu_card{ nullptr };
	int list_command{ 0 };

	bool OnEvent(const irr::SEvent& event) override;
	bool OnCommonEvent(const irr::SEvent& event);
	void GetHoverField(int x, int y);
	void ShowMenu(int flag, int x, int y);
	void HideMenu();
	void UpdateChainButtons();
	void ShowCancelOrFinishButton(int buttonOp);
	void SetShowMark(ClientCard* pcard, bool enable);
	void ShowCardInfoInList(ClientCard* pcard, irr::gui::IGUIElement* element, irr::gui::IGUIElement* parent);
	void SetResponseSelectedCards() const;
	void SetResponseSelectedOption() const;
	void CancelOrFinish();
};

}

//special cards
#define CARD_QUESTION		38723936

#endif //CLIENT_FIELD_H
