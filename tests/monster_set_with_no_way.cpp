// A monster an effect Sets is left where it is when it has no way to be Set,
// as a monster with no way to be Normal Summoned is. The Set found no
// procedure, asked its player to choose among none, and took the procedure
// from before the start of the list it had not filled: whatever lay there,
// followed as an effect or Set with no Tributes.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "ocgapi.h"
#include "ocgapi_constants.h"
// 300 is player 0's monster that Sets 301, a Level 7 monster in the hand that
// needs two Tributes; 302 fills the Decks.
static void data(void*, uint32_t code, OCG_CardData* d) {
	*d = {}; d->code=code; d->attribute=ATTRIBUTE_LIGHT; d->race=RACE_WARRIOR;
	d->type=code==300?TYPE_MONSTER|TYPE_EFFECT:TYPE_MONSTER|TYPE_NORMAL;
	d->level=code==301?7:4; d->attack=1000; d->defense=1000;
}
// 300's effect (EFFECT_TYPE_IGNITION in the Monster Zone): player 0 Sets 301
// from the hand, ignoring the count of Normal Summons and Sets. It is a chain
// link, so the Set waits for the chain to end.
static const char driver_script[] = R"(local s=c300
function s.initial_effect(c)
 local e=Effect.CreateEffect(c)
 e:SetType(0x40)
 e:SetRange(0x04)
 e:SetOperation(s.op)
 c:RegisterEffect(e)
end
function s.op(e,tp)
 Duel.MSet(tp,Duel.GetFirstMatchingCard(Card.IsCode,tp,0x02,0,nil,301),true,nil)
end)";
static int script(void*, OCG_Duel d, const char* name) {
	if(std::strcmp(name,"c300.lua")==0) return OCG_LoadScript(d,driver_script,sizeof(driver_script)-1,name);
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
int main() {
	OCG_DuelOptions o{}; o.seed[0]=1; o.team1={8000,0,0}; o.team2={8000,0,0};
	o.cardReader=data; o.scriptReader=script;
	OCG_Duel d{}; assert(OCG_CreateDuel(&d,&o)==OCG_DUEL_CREATION_SUCCESS);
	auto put=[&](uint8_t team, uint32_t code, uint32_t loc, uint32_t seq) {
		OCG_NewCardInfo c{}; c.team=team; c.code=code; c.con=team; c.loc=loc; c.seq=seq;
		c.pos=loc==LOCATION_MZONE?POS_FACEUP_ATTACK:POS_FACEDOWN; OCG_DuelNewCard(d,&c);
	};
	// Player 0 controls 300 alone, one Tribute where 301 needs two.
	put(0,300,LOCATION_MZONE,0);
	put(0,301,LOCATION_HAND,0);
	for(uint32_t seq=0;seq<5;++seq) { put(0,302,LOCATION_DECK,seq); put(1,302,LOCATION_DECK,seq); }
	OCG_StartDuel(d);
	// Player 0 uses 300 and is asked again; every chain is passed. Anything
	// else asked, the Tributes for 301 among them, fails the test.
	int idle{};
	for(int round=0; round<1000; ++round) {
		int status=OCG_DuelProcess(d);
		auto got=frames(d);
		if(status==OCG_DUEL_STATUS_END) break;
		if(status==OCG_DUEL_STATUS_CONTINUE) continue;
		auto& asked=got.back();
		uint32_t answer=0xffffffffu;
		if(asked.type==MSG_SELECT_IDLECMD) {
			if(++idle==2) break;
			answer=5;
		} else if(asked.type!=MSG_SELECT_CHAIN) {
			std::fprintf(stderr,"asked %u\n",asked.type);
			return 1;
		}
		OCG_DuelSetResponse(d,&answer,4);
	}
	// 301 is still in player 0's hand, and player 0 controls 300 alone.
	assert(idle==2);
	assert(OCG_DuelQueryCount(d,0,LOCATION_HAND)==1);
	assert(OCG_DuelQueryCount(d,0,LOCATION_MZONE)==1);
	OCG_DestroyDuel(d);
}
