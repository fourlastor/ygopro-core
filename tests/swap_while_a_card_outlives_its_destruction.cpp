// An exchange of hidden cards while a selection waits leaves that selection
// its answer. The exchange brought the duel up to date as a card's move does
// (adjust_instant), which queues the destruction of a face-up card that
// destroys itself and has outlived it: the destruction ran before the
// selection once it was answered, and ended by setting the answer to 0, so a
// move to the End Phase was taken for the first Normal Summon offered.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "ocgapi.h"
#include "ocgapi_constants.h"
// 400 is player 0's monster that destroys itself and cannot be destroyed by
// card effects; 401 and 402 are Level 4 monsters for the hands and the Decks.
static void data(void*, uint32_t code, OCG_CardData* d) {
	*d = {}; d->code=code; d->attribute=ATTRIBUTE_LIGHT; d->race=RACE_WARRIOR;
	d->type=code==400?TYPE_MONSTER|TYPE_EFFECT:TYPE_MONSTER|TYPE_NORMAL;
	d->level=4; d->attack=1000; d->defense=1000;
}
// 400's effects, each EFFECT_TYPE_SINGLE with EFFECT_FLAG_SINGLE_RANGE in the
// Monster Zone: EFFECT_SELF_DESTROY (141) and EFFECT_INDESTRUCTABLE_EFFECT
// (41). Earthbound Immortal Ccarayhua, Tribute Summoned with Hardened Armed
// Dragon, with no face-up Field Spell, is such a card.
static const char outliving_script[] = R"(local s=c400
function s.initial_effect(c)
 local e1=Effect.CreateEffect(c)
 e1:SetType(0x1)
 e1:SetProperty(0x20000)
 e1:SetRange(0x04)
 e1:SetCode(141)
 c:RegisterEffect(e1)
 local e2=Effect.CreateEffect(c)
 e2:SetType(0x1)
 e2:SetProperty(0x20000)
 e2:SetRange(0x04)
 e2:SetCode(41)
 e2:SetValue(1)
 c:RegisterEffect(e2)
end)";
static int script(void*, OCG_Duel d, const char* name) {
	if(std::strcmp(name,"c400.lua")==0) return OCG_LoadScript(d,outliving_script,sizeof(outliving_script)-1,name);
	return 0;
}
struct Frame { uint8_t type; std::vector<uint8_t> body; };
// The messages of the duel's buffer: each its type and what follows it.
static std::vector<Frame> frames(OCG_Duel d) {
	uint32_t n{}; auto* p=(uint8_t*)OCG_DuelGetMessage(d,&n); std::vector<Frame> out;
	for(uint32_t i=0;i+5<=n;) {
		uint32_t len; std::memcpy(&len,p+i,4);
		out.push_back({p[i+4], std::vector<uint8_t>(p+i+5,p+i+4+len)});
		i+=4+len;
	}
	return out;
}
// Processes the duel to its next selection, passing every chain, and gives
// that selection; a retry asked fails the test.
static Frame next_selection(OCG_Duel d) {
	for(int round=0; round<1000; ++round) {
		int status=OCG_DuelProcess(d);
		auto got=frames(d);
		for(auto& frame : got) {
			if(frame.type==MSG_RETRY) {
				std::fprintf(stderr,"the answer was refused\n");
				assert(false);
			}
		}
		assert(status!=OCG_DUEL_STATUS_END);
		if(status==OCG_DUEL_STATUS_CONTINUE) continue;
		auto& asked=got.back();
		if(asked.type!=MSG_SELECT_CHAIN) return asked;
		uint32_t pass=0xffffffffu;
		OCG_DuelSetResponse(d,&pass,4);
	}
	assert(false);
	return {};
}
int main() {
	OCG_DuelOptions o{}; o.seed[0]=1; o.team1={8000,0,0}; o.team2={8000,0,0};
	o.cardReader=data; o.scriptReader=script;
	OCG_Duel d{}; assert(OCG_CreateDuel(&d,&o)==OCG_DUEL_CREATION_SUCCESS);
	auto put=[&](uint8_t team, uint32_t code, uint32_t loc, uint32_t seq) {
		OCG_NewCardInfo c{}; c.team=team; c.code=code; c.con=team; c.loc=loc; c.seq=seq;
		c.pos=loc==LOCATION_MZONE?POS_FACEUP_ATTACK:POS_FACEDOWN; OCG_DuelNewCard(d,&c);
	};
	put(0,400,LOCATION_MZONE,0);
	put(0,401,LOCATION_HAND,0);
	for(uint32_t seq=0;seq<5;++seq) { put(0,402,LOCATION_DECK,seq); put(1,402,LOCATION_DECK,seq); }
	OCG_StartDuel(d);
	// Player 0's first Main Phase: 400 has outlived its destruction there.
	auto asked=next_selection(d);
	assert(asked.type==MSG_SELECT_IDLECMD && asked.body[0]==0);
	const uint32_t hand=OCG_DuelQueryCount(d,0,LOCATION_HAND);
	assert(OCG_DuelQueryCount(d,0,LOCATION_MZONE)==1);
	// The world is dealt again: the hand's 401 goes to the Deck, a 402 comes.
	assert(OCG_DuelSwapHiddenCards(d,0,LOCATION_HAND,0,LOCATION_DECK,0)==1);
	// Player 0 moves to the End Phase (7): the next selection is player 1's,
	// in its own Main Phase, and player 0 has Normal Summoned nothing.
	uint32_t end_phase=7;
	OCG_DuelSetResponse(d,&end_phase,4);
	asked=next_selection(d);
	if(asked.type!=MSG_SELECT_IDLECMD || asked.body[0]!=1) {
		std::fprintf(stderr,"asked %u of player %u\n",asked.type,asked.body[0]);
		return 1;
	}
	assert(OCG_DuelQueryCount(d,0,LOCATION_HAND)==hand);
	assert(OCG_DuelQueryCount(d,0,LOCATION_MZONE)==1);
	OCG_DestroyDuel(d);
}
