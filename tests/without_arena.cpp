// A duel made without an arena plays as one made with it, the same messages for
// the same answers; it has no arena to tell of and none to snapshot.
#include <cassert>
#include <cstring>
#include <vector>
#include "ocgapi.h"
#include "ocgapi_constants.h"
static void data(void*, uint32_t code, OCG_CardData* d) { *d = {}; d->code=code; d->type=TYPE_MONSTER|TYPE_EFFECT; d->level=4; d->attribute=ATTRIBUTE_LIGHT; d->race=RACE_WARRIOR; d->attack=1000; d->defense=1000; }
static const char effect_script[] = R"(local s=c100
function s.initial_effect(c)
 local e=Effect.CreateEffect(c)
 e:SetType(0x40)
 e:SetRange(0x04)
 e:SetOperation(s.op)
 c:RegisterEffect(e)
end
function s.op(e,tp,eg,ep,ev,re,r,rp)
 local g=Duel.SelectMatchingCard(tp,Card.IsAbleToHand,tp,0x01,0,1,1,nil)
 Duel.SendtoHand(g,nil,0x40)
end)";
static const char chain_script[] = R"(local s=c102
function s.initial_effect(c)
 local e=Effect.CreateEffect(c)
 e:SetType(0x100)
 e:SetCode(1027)
 e:SetRange(0x04)
 e:SetCondition(function() return true end)
 e:SetOperation(function() end)
 c:RegisterEffect(e)
end)";
static int script(void*, OCG_Duel d, const char* name) {
	if(std::strcmp(name,"c100.lua")==0) return OCG_LoadScript(d,effect_script,sizeof(effect_script)-1,name);
	if(std::strcmp(name,"c102.lua")==0) return OCG_LoadScript(d,chain_script,sizeof(chain_script)-1,name);
	return 0;
}
static OCG_Duel make(bool arena) {
	OCG_DuelOptions o{}; o.seed[0]=1; o.team1={8000,0,0}; o.team2={8000,0,0}; o.cardReader=data; o.scriptReader=script;
	OCG_Duel d{}; assert((arena ? OCG_CreateDuel(&d,&o) : OCG_CreateDuelWithoutArena(&d,&o))==OCG_DUEL_CREATION_SUCCESS);
	OCG_NewCardInfo monster{}; monster.team=0; monster.code=100; monster.con=0; monster.loc=LOCATION_MZONE; monster.pos=POS_FACEUP_ATTACK;
	OCG_DuelNewCard(d,&monster);
	OCG_NewCardInfo deck{}; deck.team=0; deck.code=101; deck.con=0; deck.loc=LOCATION_DECK; deck.pos=POS_FACEDOWN_DEFENSE;
	OCG_DuelNewCard(d,&deck);
	deck.code=103; deck.seq=1; OCG_DuelNewCard(d,&deck);
	OCG_NewCardInfo chain{}; chain.team=1; chain.code=102; chain.con=1; chain.loc=LOCATION_MZONE; chain.pos=POS_FACEUP_ATTACK;
	OCG_DuelNewCard(d,&chain);
	OCG_StartDuel(d);
	return d;
}
// What the duel says until it waits for an answer or ends, after `answer` if one is given.
static std::vector<uint8_t> told(OCG_Duel d, const void* answer, uint32_t length, int& status) {
	if(answer) OCG_DuelSetResponse(d,answer,length);
	std::vector<uint8_t> out;
	do { status=OCG_DuelProcess(d); uint32_t n{}; auto* p=static_cast<uint8_t*>(OCG_DuelGetMessage(d,&n)); out.insert(out.end(),p,p+n); } while(status==OCG_DUEL_STATUS_CONTINUE);
	return out;
}
static bool has(const std::vector<uint8_t>& b, uint8_t type) { for(size_t i=0;i+5<=b.size();) { uint32_t n; std::memcpy(&n,&b[i],4); if(n && i+4+n<=b.size() && b[i+4]==type) return true; i+=4+n; } return false; }
int main() {
	OCG_Duel with=make(true), without=make(false);
	int a{}, b{};
	auto first=told(with,nullptr,0,a);
	assert(first==told(without,nullptr,0,b) && a==b && a==OCG_DUEL_STATUS_AWAITING);
	assert(OCG_DuelArenaUsed(with)>0 && OCG_DuelArenaUsed(without)==0);
	OCG_DuelSnapshot s{}; assert(OCG_DuelCreateSnapshot(without,&s)==OCG_DUEL_SNAPSHOT_NO_ARENA && !s);
	// The monster's effect, the chain the other player passes, the card it brings to hand.
	uint32_t activate=5, pass=0xffffffffu, pick[3]={0,1,0};
	auto x=told(with,&activate,4,a), y=told(without,&activate,4,b);
	assert(x==y && a==b);
	for(int i=0;i<4 && has(x,MSG_SELECT_CHAIN);++i) { x=told(with,&pass,4,a); y=told(without,&pass,4,b); assert(x==y && a==b); }
	assert(has(x,MSG_SELECT_CARD));
	x=told(with,pick,sizeof(pick),a); y=told(without,pick,sizeof(pick),b);
	assert(x==y && a==b && !x.empty());
	OCG_DestroyDuel(with); OCG_DestroyDuel(without);
}
