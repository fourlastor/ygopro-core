// A duel whose arena runs out ends there, and its host goes on: Lua is told by
// a null block that there is no room, a stack it grows stays whole, and the
// duel's destruction takes nothing from the full arena.
#include <cassert>
#include <cstring>
#include "ocgapi.h"
#include "ocgapi_constants.h"
static void data(void*, uint32_t code, OCG_CardData* d) { *d = {}; d->code=code; d->type=TYPE_MONSTER|TYPE_EFFECT; d->level=4; d->attribute=ATTRIBUTE_LIGHT; d->race=RACE_WARRIOR; d->attack=1000; d->defense=1000; }
// Fills the arena with tables it keeps, in arrays of a thousand, so that no
// block of it is larger than the kept list's; lets ten thousand of them go;
// then calls down until the stack needs a block that no list holds.
static const char fill_script[] = R"(local s=c200
function s.initial_effect(c)
 local kept={}
 pcall(function()
  while true do
   local some={}
   kept[#kept+1]=some
   for i=1,1000 do some[i]={} end
  end
 end)
 for i=1,10 do kept[i]=nil end
 collectgarbage()
 local function deep(n) if n==0 then return 0 end return deep(n-1)+1 end
 pcall(deep,100000)
end)";
static int script(void*, OCG_Duel d, const char* name) {
	if(std::strcmp(name,"c200.lua")==0) return OCG_LoadScript(d,fill_script,sizeof(fill_script)-1,name);
	return 0;
}
static int told_full{};
static void log(void*, const char* message, int type) {
	if(type==OCG_LOG_TYPE_ERROR && std::strcmp(message,"The duel's arena is full: the duel cannot go on")==0) ++told_full;
}
static OCG_DuelOptions options() {
	OCG_DuelOptions o{}; o.seed[0]=1; o.team1={8000,0,0}; o.team2={8000,0,0}; o.cardReader=data; o.scriptReader=script; o.logHandler=log;
	return o;
}
int main() {
	auto o=options();
	OCG_Duel d{}; assert(OCG_CreateDuel(&d,&o)==OCG_DUEL_CREATION_SUCCESS);
	OCG_NewCardInfo card{}; card.team=0; card.code=200; card.con=0; card.loc=LOCATION_HAND; card.pos=POS_FACEDOWN_DEFENSE;
	OCG_DuelNewCard(d,&card);
	OCG_StartDuel(d);
	assert(OCG_DuelProcess(d)==OCG_DUEL_STATUS_END && told_full==1);
	OCG_DestroyDuel(d);
	// The thread's next duel takes the block the last one filled, cleared.
	OCG_Duel next{}; assert(OCG_CreateDuel(&next,&o)==OCG_DUEL_CREATION_SUCCESS);
	OCG_StartDuel(next);
	int status{}; for(int i=0;i<16 && (status=OCG_DuelProcess(next))==OCG_DUEL_STATUS_CONTINUE;++i) {}
	assert(status==OCG_DUEL_STATUS_AWAITING && told_full==1);
	OCG_DestroyDuel(next);
}
