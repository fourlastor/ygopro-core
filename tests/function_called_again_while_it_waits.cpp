// A script function called again while a call of it waits begins a coroutine
// of its own, which ends first, and the call that waited then goes on. Here an
// adjustment sends a monster to the Graveyard, as Rivalry of Warlords' does, and
// waits on the send; a continuous effect that waits for chains (Magical Thorn's)
// resolves on that send, after which the engine adjusts again, which calls the
// adjustment while it waits. That call was refused as a recursive event
// trigger, and the coroutine that waited was deleted with it, so the
// adjustment was later begun anew with its resumption's values for parameters.
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "ocgapi.h"
#include "ocgapi_constants.h"
// 100 is a monster of player 0's, 102 and 103 Continuous Spells, 104 fills the
// Decks.
static void data(void*, uint32_t code, OCG_CardData* d) {
	*d = {}; d->code=code; d->defense=1000;
	if(code==102 || code==103) { d->type=TYPE_SPELL|TYPE_CONTINUOUS; return; }
	d->type=TYPE_MONSTER; d->level=4; d->attribute=ATTRIBUTE_LIGHT; d->race=RACE_WARRIOR; d->attack=1000;
}
// 102's adjustment sends a face-up 100 to the Graveyard, and says where each
// of its calls begins and ends, numbered by how many are under way.
static const char adjust_script[] = R"(local s=c102
function s.initial_effect(c)
 local e=Effect.CreateEffect(c)
 e:SetType(0x802)
 e:SetCode(1040)
 e:SetRange(0x08)
 e:SetOperation(s.op)
 c:RegisterEffect(e)
end
s.depth=0
function s.op(e,tp)
 s.depth=s.depth+1
 local depth=s.depth
 Debug.Message("begin "..depth)
 local g=Duel.GetMatchingGroup(Card.IsCode,tp,0x04,0,nil,100)
 if #g>0 then Duel.SendtoGrave(g,0x400) end
 Debug.Message("end "..depth)
 s.depth=s.depth-1
end)";
// 103 deals 100 damage as a card goes to the Graveyard, an effect that waits
// for chains (EFFECT_FLAG_DELAY), as Magical Thorn's does.
static const char thorn_script[] = R"(local s=c103
function s.initial_effect(c)
 local e=Effect.CreateEffect(c)
 e:SetType(0x802)
 e:SetProperty(0x10000)
 e:SetCode(1014)
 e:SetRange(0x08)
 e:SetOperation(s.op)
 c:RegisterEffect(e)
end
function s.op(e,tp)
 Duel.Damage(1-tp,100,0x40)
end)";
// The other cards have no effects.
static int script(void*, OCG_Duel d, const char* name) {
	if(std::strcmp(name,"c102.lua")==0) return OCG_LoadScript(d,adjust_script,sizeof(adjust_script)-1,name);
	if(std::strcmp(name,"c103.lua")==0) return OCG_LoadScript(d,thorn_script,sizeof(thorn_script)-1,name);
	unsigned code{};
	if(std::sscanf(name,"c%u.lua",&code)!=1) return 0;
	const std::string none="local s=c"+std::to_string(code)+"\nfunction s.initial_effect(c) end";
	return OCG_LoadScript(d,none.c_str(),static_cast<uint32_t>(none.size()),name);
}
static std::vector<std::string> errors, said;
static void log(void*, const char* text, int type) {
	(type==OCG_LOG_TYPE_ERROR ? errors : said).emplace_back(text);
}
int main() {
	OCG_DuelOptions o{}; o.seed[0]=1; o.team1={8000,0,0}; o.team2={8000,0,0};
	o.cardReader=data; o.scriptReader=script; o.logHandler=log;
	OCG_Duel d{}; assert(OCG_CreateDuel(&d,&o)==OCG_DUEL_CREATION_SUCCESS);
	auto put=[&](uint8_t team, uint32_t code, uint32_t loc, uint32_t seq, uint32_t pos) {
		OCG_NewCardInfo c{}; c.team=team; c.code=code; c.con=team; c.loc=loc; c.seq=seq; c.pos=pos;
		OCG_DuelNewCard(d,&c);
	};
	put(0,100,LOCATION_MZONE,0,POS_FACEUP_ATTACK);
	put(0,102,LOCATION_SZONE,0,POS_FACEUP); put(0,103,LOCATION_SZONE,1,POS_FACEUP);
	for(uint32_t seq=0;seq<5;++seq) { put(0,104,LOCATION_DECK,seq,POS_FACEDOWN_DEFENSE); put(1,104,LOCATION_DECK,seq,POS_FACEDOWN_DEFENSE); }
	OCG_StartDuel(d);
	// The adjustments are made before player 0 is first asked what to do.
	for(int round=0; round<100; ++round) {
		int status=OCG_DuelProcess(d);
		if(status!=OCG_DUEL_STATUS_CONTINUE) break;
	}
	for(auto& e : errors) std::fprintf(stderr,"error: %s\n",e.c_str());
	assert(errors.empty());
	// The adjustment was called again while it waited on its send, that call
	// ended first and the first went on to its end; the monster was sent.
	const std::vector<std::string> nested{"begin 1", "begin 2", "end 2", "end 1"};
	bool found=false;
	for(size_t at=0; at+nested.size()<=said.size() && !found; ++at)
		found=std::equal(nested.begin(), nested.end(), said.begin()+at);
	assert(found);
	assert(OCG_DuelQueryCount(d,0,LOCATION_GRAVE)==1);
	OCG_DestroyDuel(d);
}
