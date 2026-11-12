// A Trap Monster whose control the rules give back to a player with no
// Spell & Trap Zone left is destroyed, as a monster that finds no Monster Zone
// is. It stayed where it was, and the adjustment that gives control back
// asked again for ever, until the duel's arena was full.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "ocgapi.h"
#include "ocgapi_constants.h"
// 200 is player 0's Trap Monster to be, 202 a Trap of no effect, 203 player
// 0's monster that does the rest, 204 fills the Decks.
static void data(void*, uint32_t code, OCG_CardData* d) {
	*d = {}; d->code=code; d->attribute=ATTRIBUTE_LIGHT; d->race=RACE_WARRIOR;
	d->type=(code==200||code==202)?TYPE_TRAP:TYPE_MONSTER|TYPE_EFFECT;
	d->level=4; d->attack=1000; d->defense=1000;
}
// 203's effect (EFFECT_TYPE_IGNITION in the Monster Zone), the first time:
// 200 becomes a Trap Monster, summoned from its Spell & Trap Zone, and player
// 1 controls it by an effect (EFFECT_SET_CONTROL) kept here. The second time:
// player 0 Sets 202 from the hand in the zone 200 left, and that effect ends.
static const char driver_script[] = R"(local s=c203
s.step=0
function s.initial_effect(c)
 local e=Effect.CreateEffect(c)
 e:SetType(0x40)
 e:SetRange(0x04)
 e:SetOperation(s.op)
 c:RegisterEffect(e)
end
function s.op(e,tp)
 local c=e:GetHandler()
 s.step=s.step+1
 if s.step==1 then
  local t=Duel.GetFirstMatchingCard(Card.IsCode,tp,0x08,0,nil,200)
  t:AddMonsterAttribute(0x24)
  Duel.SpecialSummon(t,0,tp,tp,true,false,0x4)
  local control=Effect.CreateEffect(c)
  control:SetType(0x1)
  control:SetCode(4)
  control:SetValue(1-tp)
  t:RegisterEffect(control)
  s.control=control
 else
  Duel.SSet(tp,Duel.GetFirstMatchingCard(Card.IsCode,tp,0x02,0,nil,202))
  s.control:Reset()
 end
end)";
static int script(void*, OCG_Duel d, const char* name) {
	if(std::strcmp(name,"c203.lua")==0) return OCG_LoadScript(d,driver_script,sizeof(driver_script)-1,name);
	return 0;
}
static int told_full{};
static void log(void*, const char* message, int type) {
	if(type==OCG_LOG_TYPE_ERROR && std::strcmp(message,"The duel's arena is full: the duel cannot go on")==0) ++told_full;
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
	o.cardReader=data; o.scriptReader=script; o.logHandler=log;
	OCG_Duel d{}; assert(OCG_CreateDuel(&d,&o)==OCG_DUEL_CREATION_SUCCESS);
	auto put=[&](uint8_t team, uint32_t code, uint32_t loc, uint32_t seq) {
		OCG_NewCardInfo c{}; c.team=team; c.code=code; c.con=team; c.loc=loc; c.seq=seq;
		c.pos=loc==LOCATION_MZONE?POS_FACEUP_ATTACK:POS_FACEDOWN; OCG_DuelNewCard(d,&c);
	};
	// Player 0's Spell & Trap Zones are all taken: 200 in the first, 202 in
	// the others; another 202 is in the hand.
	put(0,203,LOCATION_MZONE,0);
	put(0,200,LOCATION_SZONE,0);
	for(uint32_t seq=1;seq<5;++seq) put(0,202,LOCATION_SZONE,seq);
	put(0,202,LOCATION_HAND,0);
	for(uint32_t seq=0;seq<5;++seq) { put(0,204,LOCATION_DECK,seq); put(1,204,LOCATION_DECK,seq); }
	OCG_StartDuel(d);
	// Player 0 uses 203 twice and is asked again; every chain is passed, and a
	// zone asked for is the first free one.
	int idle{};
	for(int round=0; round<1000 && idle<3; ++round) {
		int status=OCG_DuelProcess(d);
		auto got=frames(d);
		if(status==OCG_DUEL_STATUS_END) break;
		if(status==OCG_DUEL_STATUS_CONTINUE) continue;
		auto& asked=got.back();
		uint32_t answer=0xffffffffu;
		switch(asked.type) {
		case MSG_SELECT_IDLECMD: answer=++idle<3?5:7; break;
		case MSG_SELECT_CHAIN: break;
		case MSG_SELECT_PLACE: case MSG_SELECT_DISFIELD: {
			uint8_t player=asked.body[0]; uint32_t taken; std::memcpy(&taken,&asked.body[2],4);
			uint32_t bit=0;
			while(bit<32 && (taken>>bit&1)) ++bit;
			assert(bit<32);
			uint8_t place[3]={uint8_t(bit<16?player:1-player), uint8_t(bit%16<8?LOCATION_MZONE:LOCATION_SZONE), uint8_t(bit%8)};
			OCG_DuelSetResponse(d,place,sizeof(place));
			continue;
		}
		default: std::fprintf(stderr,"asked %u\n",asked.type); return 1;
		}
		OCG_DuelSetResponse(d,&answer,4);
	}
	// The duel went on and asked player 0 again; 200 is in player 0's
	// Graveyard and neither player controls it.
	assert(told_full==0);
	assert(idle==3);
	assert(OCG_DuelQueryCount(d,0,LOCATION_GRAVE)==1);
	assert(OCG_DuelQueryCount(d,0,LOCATION_MZONE)==1 && OCG_DuelQueryCount(d,1,LOCATION_MZONE)==0);
	OCG_DestroyDuel(d);
}
