/*
 * Copyright (c) 2019, Dylam De La Torre, (DyXel)
 * Copyright (c) 2019-2025, Edoardo Lolletti (edo9300) <edoardo762@gmail.com>
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#include <cstring> //std::memcpy
#include <new> //std::nothrow
#include <vector>
#include "ocgapi.h"
#include "interpreter.h"
#include "duel.h"
#include "field.h"
#include "effect.h"

void OCG_GetVersion(int* major, int* minor) {
	if(major)
		*major = OCG_VERSION_MAJOR;
	if(minor)
		*minor = OCG_VERSION_MINOR;
}

// A duel made with an arena keeps all it allocates in a block of its own, which
// is what lets it be snapshotted; one made without allocates as the host does,
// bounded only by the machine.
static int create_duel(OCG_Duel* out_ocg_duel, const OCG_DuelOptions* options_ptr, bool with_arena) {
	if(out_ocg_duel == nullptr)
		return OCG_DUEL_CREATION_NO_OUTPUT;
	auto options = *options_ptr;
	if(options.cardReader == nullptr) {
		*out_ocg_duel = nullptr;
		return OCG_DUEL_CREATION_NULL_DATA_READER;
	}
	if(options.scriptReader == nullptr) {
		*out_ocg_duel = nullptr;
		return OCG_DUEL_CREATION_NULL_SCRIPT_READER;
	}
	if(options.logHandler == nullptr) {
		options.logHandler = [](void* /*payload*/, const char* /*string*/, int /*type*/) {};
		options.payload3 = nullptr;
	}
	if(options.cardReaderDone == nullptr) {
		options.cardReaderDone = [](void* /*payload*/, OCG_CardData* /*data*/) {};
		options.payload4 = nullptr;
	}
	if(options.seed[0] == 0 && options.seed[1] == 0 && options.seed[2] == 0 && options.seed[3] == 0)
		return OCG_DUEL_CREATION_NULL_RNG_SEED;
	bool valid_lua_lib = true;
	// The control object is intentionally outside the arena.  The duel root and
	// every allocation made while entering the core live at stable arena offsets.
	duel_arena* arena = nullptr;
	duel* duelPtr = nullptr;
	try {
		if(with_arena) {
			// The WC2011 full deck pool can retain substantially more Lua/group
			// bookkeeping than the early prototype fixtures.  Snapshots copy only
			// arena.used(), so reserve address space generously without increasing
			// per-snapshot payload.
			arena = new duel_arena(256u * 1024u * 1024u);
			duel_arena_scope scope(arena);
			duelPtr = new duel(options, valid_lua_lib, arena);
		} else {
			duelPtr = new duel(options, valid_lua_lib);
		}
	} catch(const std::bad_alloc&) {
		delete arena;
		duelPtr = nullptr;
	}
	if(duelPtr == nullptr)
		return OCG_DUEL_CREATION_NOT_CREATED;
	if(!valid_lua_lib) {
		duel_arena_scope scope(arena);
		delete duelPtr;
		delete arena;
		return OCG_DUEL_CREATION_INCOMPATIBLE_LUA_API;
	}
	*out_ocg_duel = static_cast<OCG_Duel>(duelPtr);
	return OCG_DUEL_CREATION_SUCCESS;
}

int OCG_CreateDuel(OCG_Duel* out_ocg_duel, const OCG_DuelOptions* options_ptr) {
	return create_duel(out_ocg_duel, options_ptr, true);
}

int OCG_CreateDuelWithoutArena(OCG_Duel* out_ocg_duel, const OCG_DuelOptions* options_ptr) {
	return create_duel(out_ocg_duel, options_ptr, false);
}

void OCG_DestroyDuel(OCG_Duel ocg_duel) {
	if(ocg_duel) {
		auto* pduel = static_cast<duel*>(ocg_duel);
		auto* arena = pduel->arena;
		duel_arena_scope scope(arena);
		delete pduel;
		delete arena;
	}
}

static void duel_new_card(OCG_Duel ocg_duel, const OCG_NewCardInfo* info_ptr) {
	auto* pduel = static_cast<duel*>(ocg_duel);
	auto& game_field = *(pduel->game_field);
	const auto& info = *info_ptr;
	if(bit::popcnt(info.loc) > 1)
		return;
	auto duelist = info.duelist;
	if(duelist == 0) {
		if(game_field.is_location_useable(info.con, info.loc, info.seq)) {
			card* pcard = pduel->new_card(info.code);
			pcard->owner = info.team;
			game_field.add_card(info.con, pcard, (uint8_t)info.loc, (uint8_t)info.seq);
			pcard->current.position = info.pos;
			if(!(info.loc & LOCATION_ONFIELD) || (info.pos & POS_FACEUP)) {
				pcard->enable_field_effect(true);
				game_field.adjust_instant();
			}
			if(info.loc & LOCATION_ONFIELD) {
				if(info.loc == LOCATION_MZONE)
					pcard->set_status(STATUS_PROC_COMPLETE, TRUE);
			}
		}
	} else {
		if(info.team > 1 || !(info.loc & (LOCATION_DECK | LOCATION_EXTRA)))
			return;
		card* pcard = pduel->new_card(info.code);
		auto& player = game_field.player[info.team];
		if(duelist > player.extra_lists_main.size()) {
			player.extra_lists_main.resize(duelist);
			player.extra_lists_extra.resize(duelist);
			player.extra_lists_hand.resize(duelist);
			player.extra_extra_p_count.resize(duelist);
		}
		--duelist;
		pcard->current.location = static_cast<uint8_t>(info.loc);
		pcard->owner = info.team;
		pcard->current.controler = info.team;
		pcard->current.position = POS_FACEDOWN_DEFENSE;
		auto& list = (info.loc == LOCATION_DECK) ? player.extra_lists_main[duelist] : player.extra_lists_extra[duelist];
		list.push_back(pcard);
		pcard->current.sequence = static_cast<uint32_t>(list.size() - 1);
	}
}

void OCG_DuelNewCard(OCG_Duel ocg_duel, const OCG_NewCardInfo* info_ptr) {
	duel_arena_scope scope(static_cast<duel*>(ocg_duel)->arena);
	try {
		duel_new_card(ocg_duel, info_ptr);
	} catch(const std::bad_alloc&) {
		// The first process ends the duel.
	}
}

void OCG_StartDuel(OCG_Duel ocg_duel) {
	auto* pduel = static_cast<duel*>(ocg_duel);
	duel_arena_scope scope(pduel->arena);
	try {
		pduel->game_field->emplace_process<Processors::Startup>();
	} catch(const std::bad_alloc&) {
		// The first process ends the duel.
	}
}

int OCG_DuelCreateSnapshot(OCG_Duel ocg_duel, OCG_DuelSnapshot* out_snapshot) {
	if(!ocg_duel || !out_snapshot)
		return OCG_DUEL_SNAPSHOT_NULL_ARGUMENT;
	auto* pduel = static_cast<duel*>(ocg_duel);
	if(!pduel->arena)
		return OCG_DUEL_SNAPSHOT_NO_ARENA;
	if(!pduel->can_snapshot())
		return OCG_DUEL_SNAPSHOT_UNSAFE_BOUNDARY;
	try {
		// Snapshot metadata and the byte image must not consume duel arena space.
		*out_snapshot = new duel::snapshot_state(pduel->make_snapshot());
	} catch(const std::bad_alloc&) {
		*out_snapshot = nullptr;
		return OCG_DUEL_SNAPSHOT_RESTORE_FAILED;
	}
	return OCG_DUEL_SNAPSHOT_SUCCESS;
}

int OCG_DuelRestoreSnapshot(OCG_Duel ocg_duel, OCG_DuelSnapshot snapshot) {
	if(!ocg_duel || !snapshot)
		return OCG_DUEL_SNAPSHOT_NULL_ARGUMENT;
	auto* pduel = static_cast<duel*>(ocg_duel);
	duel_arena_scope scope(pduel->arena);
	auto* state = static_cast<duel::snapshot_state*>(snapshot);
	if(state->owner != pduel->arena)
		return OCG_DUEL_SNAPSHOT_INVALID_OWNER;
	return pduel->restore_snapshot(*state)
		? OCG_DUEL_SNAPSHOT_SUCCESS : OCG_DUEL_SNAPSHOT_NONDETERMINISTIC_REPLAY;
}

void OCG_DuelDestroySnapshot(OCG_DuelSnapshot snapshot) {
	delete static_cast<duel::snapshot_state*>(snapshot);
}
uint64_t OCG_DuelArenaUsed(OCG_Duel ocg_duel) {
	auto* arena = ocg_duel ? static_cast<duel*>(ocg_duel)->arena : nullptr;
	return arena ? arena->used() : 0;
}
uint64_t OCG_DuelSnapshotSize(OCG_DuelSnapshot snapshot) { return snapshot ? static_cast<duel::snapshot_state*>(snapshot)->arena_image.size() : 0; }

// What the host is told, as an error, when a duel's arena has no room left:
// the duel ends there.  An allocation that finds no room throws, through Lua's
// protected calls (which take it for a script's error) or out of the core;
// either way the arena remembers it, and no entry point lets it out.
static constexpr const char* arena_full = "The duel's arena is full: the duel cannot go on";

int OCG_DuelProcess(OCG_Duel ocg_duel) {
	auto* pduel = static_cast<duel*>(ocg_duel);
	duel_arena_scope scope(pduel->arena);
	pduel->buff.clear();
	auto flag = OCG_DUEL_STATUS_END;
	bool failed = false;
	try {
		do {
			flag = pduel->game_field->process();
			pduel->generate_buffer();
		} while(pduel->buff.size() == 0 && flag == OCG_DUEL_STATUS_CONTINUE);
	} catch(const std::bad_alloc&) {
		failed = true;
	}
	if(failed || (pduel->arena && pduel->arena->ran_out())) {
		pduel->buff.clear();
		pduel->handle_message(arena_full, OCG_LOG_TYPE_ERROR);
		flag = OCG_DUEL_STATUS_END;
	}
	pduel->set_process_result(flag);
	return flag;
}

void* OCG_DuelGetMessage(OCG_Duel ocg_duel, uint32_t* length) {
	auto* pduel = static_cast<duel*>(ocg_duel);
	duel_arena_scope scope(pduel->arena);
	try {
		pduel->generate_buffer();
	} catch(const std::bad_alloc&) {
		pduel->buff.clear();
	}
	if(length)
		*length = static_cast<uint32_t>(pduel->buff.size());
	return pduel->buff.data();
}

void OCG_DuelSetResponse(OCG_Duel ocg_duel, const void* buffer, uint32_t length) {
	auto* pduel = static_cast<duel*>(ocg_duel);
	duel_arena_scope scope(pduel->arena);
	try {
		pduel->set_response(buffer, length);
	} catch(const std::bad_alloc&) {
		// The next process ends the duel.
	}
}

int OCG_LoadScript(OCG_Duel ocg_duel, const char* buffer, uint32_t length, const char* name) {
	auto* pduel = static_cast<duel*>(ocg_duel);
	duel_arena_scope scope(pduel->arena);
	try {
		return pduel->lua->load_script(buffer, length, name);
	} catch(const std::bad_alloc&) {
		return 0;
	}
}

uint32_t OCG_DuelQueryCount(OCG_Duel ocg_duel, uint8_t team, uint32_t loc) {
	auto* pduel = static_cast<duel*>(ocg_duel);
	duel_arena_scope scope(pduel->arena);
	if(team > 1)
		return 0;
	if(bit::popcnt(loc) != 1)
		return 0;
	auto& player = pduel->game_field->player[team];
	if(loc == LOCATION_HAND)
		return static_cast<uint32_t>(player.list_hand.size());
	if(loc == LOCATION_GRAVE)
		return static_cast<uint32_t>(player.list_grave.size());
	if (loc == LOCATION_REMOVED)
		return static_cast<uint32_t>(player.list_remove.size());
	if (loc == LOCATION_EXTRA)
		return static_cast<uint32_t>(player.list_extra.size());
	if (loc == LOCATION_DECK)
		return static_cast<uint32_t>(player.list_main.size());
	uint32_t count = 0;
	if(loc == LOCATION_MZONE) {
		for(auto& pcard : player.list_mzone)
			if(pcard) ++count;
	}
	if(loc == LOCATION_SZONE) {
		for(auto& pcard : player.list_szone)
			if(pcard) ++count;
	}
	return count;
}
template<typename T>
void insert_value_int(std::vector<uint8_t>& vec, T val) {
	const auto vec_size = vec.size();
	const auto val_size = sizeof(T);
	vec.resize(vec_size + val_size);
	std::memcpy(&vec[vec_size], &val, val_size);
}
template<typename T, typename T2>
ForceInline void insert_value(std::vector<uint8_t>& vec, T2 val) {
	insert_value_int<T>(vec, static_cast<T>(val));
}

static void* duel_query(OCG_Duel ocg_duel, uint32_t* length, const OCG_QueryInfo* info_ptr) {
	const auto& info = *info_ptr;
	auto* pduel = static_cast<duel*>(ocg_duel);
	if(bit::popcnt(info.loc & ~LOCATION_OVERLAY) != 1)
		return nullptr;
	pduel->query_buffer.clear();
	card* pcard = nullptr;
	if(info.loc & LOCATION_OVERLAY) {
		auto olcard = pduel->game_field->get_field_card(info.con, (info.loc & LOCATION_OVERLAY), info.seq);
		if(olcard && olcard->xyz_materials.size() > info.overlay_seq) {
			pcard = olcard->xyz_materials[info.overlay_seq];
		}
	} else {
		pcard = pduel->game_field->get_field_card(info.con, info.loc, info.seq);
	}
	if(pcard == nullptr) {
		if(length)
			*length = 0;
		return nullptr;
	} else {
		pcard->get_infos(info.flags);
	}
	if(length)
		*length = static_cast<uint32_t>(pduel->query_buffer.size());
	return pduel->query_buffer.data();
}

static void* duel_query_location(OCG_Duel ocg_duel, uint32_t* length, const OCG_QueryInfo* info_ptr) {
	const auto& info = *info_ptr;
	auto* pduel = static_cast<duel*>(ocg_duel);
	auto& buffer = pduel->query_buffer;
	auto populate = [&flags = info.flags, &buffer](const card_vector& list) {
		for(auto& pcard : list) {
			if(pcard == nullptr) {
				insert_value<int16_t>(buffer, 0);
			} else {
				pcard->get_infos(flags);
			}
		}
	};
	buffer.clear();
	if(info.con <= 1u && bit::popcnt(info.loc & ~LOCATION_OVERLAY) == 1) {
		if(info.loc & LOCATION_OVERLAY) {
			insert_value<int16_t>(buffer, 0);
		} else {
			auto& player = pduel->game_field->player[info.con];
			if(info.loc == LOCATION_MZONE)
				populate(player.list_mzone);
			else if(info.loc == LOCATION_SZONE)
				populate(player.list_szone);
			else if(info.loc == LOCATION_HAND)
				populate(player.list_hand);
			else if(info.loc == LOCATION_GRAVE)
				populate(player.list_grave);
			else if(info.loc == LOCATION_REMOVED)
				populate(player.list_remove);
			else if(info.loc == LOCATION_EXTRA)
				populate(player.list_extra);
			else if(info.loc == LOCATION_DECK)
				populate(player.list_main);
		}
		std::vector<uint8_t> tmp_vector;
		insert_value<uint32_t>(tmp_vector, buffer.size());
		buffer.insert(buffer.begin(), tmp_vector.begin(), tmp_vector.end());
	}
	if(length)
		*length = static_cast<uint32_t>(buffer.size());
	return buffer.data();
}

static void* duel_query_field(OCG_Duel ocg_duel, uint32_t* length) {
	auto* pduel = static_cast<duel*>(ocg_duel);
	auto& query = pduel->query_buffer;
	query.clear();
	//insert_value<int8_t>(query, MSG_RELOAD_FIELD);
	insert_value<uint32_t>(query, pduel->game_field->core.duel_options);
	for(int playerid = 0; playerid < 2; ++playerid) {
		auto& player = pduel->game_field->player[playerid];
		insert_value<uint32_t>(query, player.lp);
		for(auto& pcard : player.list_mzone) {
			if(pcard) {
				insert_value<uint8_t>(query, 1);
				insert_value<uint8_t>(query, pcard->current.position);
				insert_value<uint32_t>(query, pcard->xyz_materials.size());
			} else {
				insert_value<uint8_t>(query, 0);
			}
		}
		for(auto& pcard : player.list_szone) {
			if(pcard) {
				insert_value<uint8_t>(query, 1);
				insert_value<uint8_t>(query, pcard->current.position);
				insert_value<uint32_t>(query, pcard->xyz_materials.size());
			} else {
				insert_value<uint8_t>(query, 0);
			}
		}
		insert_value<uint32_t>(query, player.list_main.size());
		insert_value<uint32_t>(query, player.list_hand.size());
		insert_value<uint32_t>(query, player.list_grave.size());
		insert_value<uint32_t>(query, player.list_remove.size());
		insert_value<uint32_t>(query, player.list_extra.size());
		insert_value<uint32_t>(query, player.extra_p_count);
	}
	insert_value<uint32_t>(query, pduel->game_field->core.current_chain.size());
	for(const auto& ch : pduel->game_field->core.current_chain) {
		effect* peffect = ch.triggering_effect;
		insert_value<uint32_t>(query, peffect->get_handler()->data.code);
		loc_info info = peffect->get_handler()->get_info_location();
		insert_value<uint8_t>(query, info.controler);
		insert_value<uint8_t>(query, info.location);
		insert_value<uint32_t>(query, info.sequence);
		insert_value<uint32_t>(query, info.position);
		insert_value<uint8_t>(query, ch.triggering_controler);
		insert_value<uint8_t>(query, static_cast<uint8_t>(ch.triggering_location));
		insert_value<uint32_t>(query, ch.triggering_sequence);
		insert_value<uint64_t>(query, peffect->description);
	}
	if(length)
		*length = static_cast<uint32_t>(query.size());
	return query.data();
}

// A query that finds the arena full answers nothing.
template<typename Query>
static void* guarded_query(OCG_Duel ocg_duel, uint32_t* length, Query query) {
	duel_arena_scope scope(static_cast<duel*>(ocg_duel)->arena);
	try {
		return query();
	} catch(const std::bad_alloc&) {
		if(length)
			*length = 0;
		return nullptr;
	}
}

void* OCG_DuelQuery(OCG_Duel ocg_duel, uint32_t* length, const OCG_QueryInfo* info_ptr) {
	return guarded_query(ocg_duel, length, [&] { return duel_query(ocg_duel, length, info_ptr); });
}

void* OCG_DuelQueryLocation(OCG_Duel ocg_duel, uint32_t* length, const OCG_QueryInfo* info_ptr) {
	return guarded_query(ocg_duel, length, [&] { return duel_query_location(ocg_duel, length, info_ptr); });
}

void* OCG_DuelQueryField(OCG_Duel ocg_duel, uint32_t* length) {
	return guarded_query(ocg_duel, length, [&] { return duel_query_field(ocg_duel, length); });
}
