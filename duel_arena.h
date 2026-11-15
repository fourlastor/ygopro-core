/* Portable experimental containment allocator.  What the engine's C++ code
 * allocates is never given back: freeing cannot safely reclaim an object while
 * the engine still holds raw pointers into it.  What Lua frees is reused for
 * what Lua allocates next, by size class: Lua frees a block only once nothing
 * can reach it, and a long duel's searches would otherwise fill the arena with
 * blocks they let go long before.  The lists of those blocks live in the arena
 * itself, so a snapshot holds them with everything else. */
#ifndef DUEL_ARENA_H_
#define DUEL_ARENA_H_
#include <cstddef>
#include <cstdint>

// What a duel may take: its arena, reserved whole, its pages taken from the system only
// as the duel uses them.  A fusion's search for its materials can hold close to a gigabyte
// of groups it lets go (Chimeratech Overdragon's, through Overload Fusion, where DNA Surgery
// makes every monster a Machine).
constexpr size_t duel_arena_capacity = size_t{1024} * 1024 * 1024;
// The most of its last duel's block a thread keeps for its next duel: a block its duel used
// more of goes back to the system, so that a thread holds no more than this between duels.
constexpr size_t duel_arena_kept_most = size_t{256} * 1024 * 1024;

class duel_arena {
	uint8_t* storage;
	size_t capacity;
	size_t used_bytes{};
	// The most the duel used, which is cleared before its block serves another duel.
	size_t peak{};
	// The first freed Lua block of each size class, at the start of the arena.
	void** freed{};
	// Whether an allocation found no room since the duel began or was last
	// restored: the duel cannot go on from there.
	bool full{};
	void* obtain(size_t size);
	void give_back(void* ptr, size_t size) noexcept;
public:
	explicit duel_arena(size_t capacity);
	~duel_arena();
	void* allocate(size_t size, size_t alignment);
	void deallocate(void*) noexcept {}
	// Lua's allocator: a null `ptr` asks for a block, a `new_size` of 0 frees one.
	void* reallocate(void* ptr, size_t old_size, size_t new_size);
	bool contains(const void* ptr) const;
	uint8_t* data() const { return storage; }
	size_t used() const { return used_bytes; }
	bool ran_out() const { return full; }
	void restore_used(size_t value) { used_bytes = value; full = false; }
};

duel_arena* current_duel_arena();
class duel_arena_scope {
	duel_arena* previous;
public:
	explicit duel_arena_scope(duel_arena* arena);
	~duel_arena_scope();
};
#endif
