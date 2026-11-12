// A battle forced in the course of another (Last Turn's Duel.ForceAttack,
// resolved when an attack is announced) gives that battle back its attacker and
// its target when it ends. It left them none, and the battle going on read a
// null attacker at its next step.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "ocgapi.h"
#include "ocgapi_constants.h"
// 100 and 103 are player 0's monsters, 101 and 102 player 1's; 103 is the
// strongest. 104 fills the Decks.
static void data(void*, uint32_t code, OCG_CardData* d) {
	*d = {}; d->code=code; d->type=TYPE_MONSTER|TYPE_EFFECT; d->level=4; d->attribute=ATTRIBUTE_LIGHT;
	d->race=RACE_WARRIOR; d->attack=code==103?1500:1000; d->defense=1000;
}
// When an attack is announced, once, 102 forces 103 to battle 101: a quick
// effect (EFFECT_TYPE_QUICK_O) at EVENT_ATTACK_ANNOUNCE in the Monster Zone.
static const char force_script[] = R"(local s=c102
function s.initial_effect(c)
 local e=Effect.CreateEffect(c)
 e:SetType(0x100)
 e:SetCode(1130)
 e:SetRange(0x04)
 e:SetCountLimit(1)
 e:SetOperation(s.op)
 c:RegisterEffect(e)
end
function s.op(e,tp)
 local a=Duel.GetFirstMatchingCard(Card.IsCode,tp,0,0x04,nil,103)
 local t=Duel.GetFirstMatchingCard(Card.IsCode,tp,0x04,0,nil,101)
 Duel.ForceAttack(a,t)
end)";
static int script(void*, OCG_Duel d, const char* name) {
	if(std::strcmp(name,"c102.lua")==0) return OCG_LoadScript(d,force_script,sizeof(force_script)-1,name);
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
	OCG_DuelOptions o{}; o.seed[0]=1; o.flags=DUEL_ATTACK_FIRST_TURN; o.team1={8000,0,0}; o.team2={8000,0,0};
	o.cardReader=data; o.scriptReader=script;
	OCG_Duel d{}; assert(OCG_CreateDuel(&d,&o)==OCG_DUEL_CREATION_SUCCESS);
	auto put=[&](uint8_t team, uint32_t code, uint32_t loc, uint32_t seq) {
		OCG_NewCardInfo c{}; c.team=team; c.code=code; c.con=team; c.loc=loc; c.seq=seq;
		c.pos=loc==LOCATION_MZONE?POS_FACEUP_ATTACK:POS_FACEDOWN_DEFENSE; OCG_DuelNewCard(d,&c);
	};
	put(0,100,LOCATION_MZONE,0); put(0,103,LOCATION_MZONE,1);
	put(1,101,LOCATION_MZONE,0); put(1,102,LOCATION_MZONE,1);
	for(uint32_t seq=0;seq<5;++seq) { put(0,104,LOCATION_DECK,seq); put(1,104,LOCATION_DECK,seq); }
	OCG_StartDuel(d);
	// Player 0 goes to the Battle Phase and has 100 attack 101; player 1
	// answers the announcement with 102; every other chain is passed. The duel
	// is over for this test once the Battle Phase asks player 0 again.
	int attacks{}, battle_commands{}, forced{};
	bool again{};
	for(int round=0; round<1000 && !again; ++round) {
		int status=OCG_DuelProcess(d);
		auto got=frames(d);
		for(auto& f : got)
			attacks+=f.type==MSG_ATTACK;
		if(status==OCG_DUEL_STATUS_END) break;
		if(status==OCG_DUEL_STATUS_CONTINUE) continue;
		auto& asked=got.back();
		uint32_t answer=0xffffffffu;
		switch(asked.type) {
		case MSG_SELECT_IDLECMD: answer=6; break;
		case MSG_SELECT_BATTLECMD: again=battle_commands++>0; answer=again?3:1; break;
		case MSG_SELECT_CARD: { uint32_t first[3]={0,1,0}; OCG_DuelSetResponse(d,first,sizeof(first)); continue; }
		case MSG_SELECT_CHAIN: {
			uint32_t count; std::memcpy(&count,&asked.body[11],4);
			if(asked.body[0]==1 && count>0 && !forced) { forced=1; answer=0; }
			break;
		}
		case MSG_SELECT_EFFECTYN: case MSG_SELECT_YESNO: answer=0; break;
		default: std::fprintf(stderr,"asked %u\n",asked.type); return 1;
		}
		OCG_DuelSetResponse(d,&answer,4);
	}
	// Both battles were announced, the forced one inside the other, and the
	// Battle Phase went on to ask player 0 again.
	assert(forced==1 && attacks>=2 && again);
	OCG_DestroyDuel(d);
}
