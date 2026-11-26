#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <vector>

namespace tegu {

// A file or a stream in a playlist
struct playlist_item {
	std::wstring location;           // an absolute file path, or a URL such as an http stream
	std::wstring title;              // from the playlist file or the media's tags, empty when unknown
	std::optional<double> duration;  // seconds
	std::wstring playlist;           // the playlist file the item came from, empty for an item that didn't come from one

	bool operator==(const playlist_item&) const = default;
};

// The name to show for an item: its title, else the file name of its location, else the location
std::wstring display_name(const playlist_item& item);

// The files and streams to play one after another, the one that plays, and the order they play in.
// In shuffle, each item plays once in a random order before any plays again, and with repeat on,
// each pass after it has a new order that doesn't start with the item that ended the last. Items
// added in shuffle play later in the same pass, and previous() goes back through the items of the
// pass that played.
class playlist {
public:
	playlist();
	explicit playlist(uint64_t seed); // for a shuffle order that is the same each time

	size_t size() const { return m_entries.size(); }
	bool empty() const { return m_entries.empty(); }
	const playlist_item& operator[](size_t index) const { return m_entries[index].item; }
	std::vector<playlist_item> items() const;

	// The item that plays or played last. None while the list is empty, and after that item was
	// removed. In shuffle, the item set while none was current starts the pass, and an item set out
	// of the order plays right after the one that played, so the rest of the pass still plays.
	std::optional<size_t> current() const { return m_current; }
	void set_current(std::optional<size_t> index);

	// Replaces the items, and the item that plays
	void assign(std::vector<playlist_item> items, std::optional<size_t> current = std::nullopt);

	// Puts the items before the item at the index, or at the end for the size
	void insert(size_t at, std::vector<playlist_item> items);

	// Removes the items at the indices, in any order
	void remove(std::span<const size_t> indices);

	// Moves the items at the indices, in the order of the list, to stand together before the item at
	// the index, or at the end for the size. Returns the index of the first moved item.
	size_t move(std::span<const size_t> indices, size_t to);

	// The items without a title or a length that nobody asked about yet, which are then marked as
	// asked about, so each is asked about once
	std::vector<size_t> ask_details();

	// Takes up what the file at the location holds for each item there: its title, for an item
	// without one, and its length. Returns whether an item changed.
	bool take_details(const std::wstring& location, const std::wstring& title, std::optional<double> duration);

	// The item that plays after the current one, or before it. Without a current item, next() is the
	// first to play. With repeat on, the first follows the last.
	std::optional<size_t> next() const;
	std::optional<size_t> previous() const;

	// Whether the current item is the last before the order starts over, which is when next() is
	// the first item with repeat on and nothing without
	bool at_last() const { return m_current && !following(); }

	bool repeat() const { return m_repeat; }
	void set_repeat(bool repeat) { m_repeat = repeat; }

	// Turning shuffle on picks a new order, with the current item first.
	bool shuffle() const { return m_shuffle; }
	void set_shuffle(bool shuffle);

	// Whether the items are as a playlist file holds them, since the file was saved or read. Adding,
	// removing, moving or replacing items makes the playlist unsaved. Which item plays, the order of
	// shuffle and the details of items don't.
	bool saved() const { return m_saved; }
	void mark_saved() { m_saved = true; }

private:
	struct entry {
		playlist_item item;
		uint64_t rank = 0;      // the place in the shuffle order of this pass, ties going by the index
		uint64_t next_rank = 0; // the place in the next pass
		bool asked = false;     // about its details
	};

	// Puts the entries in the order of the old indices, and keeps the current item with its entry
	void reorder(const std::vector<size_t>& old_indices);
	void shuffle_ranks();
	uint64_t random_rank();
	uint64_t rank_after_current();

	// The item the next pass of shuffle starts with: the first of its order but the current item
	std::optional<size_t> next_pass_first() const;

	// Makes the next pass's order this pass's, starting with the item, and picks the pass after it
	void start_pass(size_t first);

	// Whether the entry at a plays before the one at b, in the list or in shuffle
	bool before(size_t a, size_t b) const;

	// The items right after and right before the current one in the order, and the order's ends,
	// without repeat
	std::optional<size_t> following() const;
	std::optional<size_t> preceding() const;
	std::optional<size_t> first() const;
	std::optional<size_t> last() const;

	std::vector<entry> m_entries;
	std::optional<size_t> m_current;
	bool m_repeat = false;
	bool m_shuffle = false;
	bool m_saved = true;
	std::mt19937_64 m_random;
};

}
