#include "playlist/playlist.hpp"

#include "util/file_uri.hpp"

#include <algorithm>
#include <filesystem>
#include <limits>

namespace tegu {

std::wstring display_name(const playlist_item& item) {
	if (!item.title.empty())
		return item.title;
	if (has_uri_scheme(item.location))
		return item.location;
	std::wstring name = std::filesystem::path(item.location).filename().wstring();
	return name.empty() ? item.location : name;
}

playlist::playlist() : m_random(std::random_device()()) {
}

playlist::playlist(uint64_t seed) : m_random(seed) {
}

std::vector<playlist_item> playlist::items() const {
	std::vector<playlist_item> out;
	out.reserve(m_entries.size());
	for (const entry& e : m_entries)
		out.push_back(e.item);
	return out;
}

void playlist::set_current(std::optional<size_t> index) {
	if (index && *index >= m_entries.size())
		index.reset();

	if (m_shuffle && index) {
		bool other = m_current && *index != *m_current;
		if (!m_current)
			m_entries[*index].rank = 0;
		else if (other && at_last() && index == next())
			start_pass(*index);
		else if (other && index != next() && index != previous())
			m_entries[*index].rank = m_entries[*m_current].rank + 1;
	}
	m_current = index;
}

void playlist::assign(std::vector<playlist_item> items, std::optional<size_t> current) {
	m_saved = false;
	m_entries.clear();
	m_entries.reserve(items.size());
	for (playlist_item& item : items)
		m_entries.push_back({std::move(item)});
	m_current = current && *current < m_entries.size() ? current : std::nullopt;
	if (m_shuffle)
		shuffle_ranks();
}

void playlist::insert(size_t at, std::vector<playlist_item> items) {
	m_saved = false;
	at = std::min(at, m_entries.size());
	std::vector<entry> added;
	added.reserve(items.size());
	for (playlist_item& item : items)
		added.push_back({std::move(item), m_shuffle ? rank_after_current() : 0, random_rank()});
	m_entries.insert(m_entries.begin() + ptrdiff_t(at), std::make_move_iterator(added.begin()), std::make_move_iterator(added.end()));
	if (m_current && *m_current >= at)
		*m_current += added.size();
}

void playlist::remove(std::span<const size_t> indices) {
	m_saved = false;
	std::vector<bool> removed(m_entries.size());
	for (size_t i : indices) {
		if (i < removed.size())
			removed[i] = true;
	}
	std::vector<size_t> kept;
	for (size_t i = 0; i < m_entries.size(); i++) {
		if (!removed[i])
			kept.push_back(i);
	}
	reorder(kept);
}

size_t playlist::move(std::span<const size_t> indices, size_t to) {
	m_saved = false;
	to = std::min(to, m_entries.size());
	std::vector<bool> moved(m_entries.size());
	for (size_t i : indices) {
		if (i < moved.size())
			moved[i] = true;
	}

	// The items that stay before the place, then the moved ones, then the rest
	std::vector<size_t> order;
	for (size_t i = 0; i < to; i++) {
		if (!moved[i])
			order.push_back(i);
	}
	size_t first = order.size();
	for (size_t i = 0; i < m_entries.size(); i++) {
		if (moved[i])
			order.push_back(i);
	}
	for (size_t i = to; i < m_entries.size(); i++) {
		if (!moved[i])
			order.push_back(i);
	}
	reorder(order);
	return first;
}

std::vector<size_t> playlist::ask_details() {
	std::vector<size_t> indices;
	for (size_t i = 0; i < m_entries.size(); i++) {
		entry& e = m_entries[i];
		if (!e.asked && (e.item.title.empty() || !e.item.duration))
			indices.push_back(i);
		e.asked = true;
	}
	return indices;
}

bool playlist::take_details(const std::wstring& location, const std::wstring& title, std::optional<double> duration) {
	bool changed = false;
	for (entry& e : m_entries) {
		playlist_item& item = e.item;
		if (item.location != location)
			continue;
		if (item.title.empty() && !title.empty()) {
			item.title = title;
			changed = true;
		}
		if (duration && item.duration != duration) {
			item.duration = duration;
			changed = true;
		}
	}
	return changed;
}

std::optional<size_t> playlist::next() const {
	if (!m_current)
		return first();
	if (std::optional<size_t> i = following())
		return i;
	if (!m_repeat)
		return std::nullopt;
	return m_shuffle ? next_pass_first() : first();
}

std::optional<size_t> playlist::next_pass_first() const {
	std::optional<size_t> found;
	for (size_t i = 0; i < m_entries.size(); i++) {
		if (i == m_current && m_entries.size() > 1)
			continue;
		const entry& e = m_entries[i];
		if (!found || e.next_rank < m_entries[*found].next_rank || (e.next_rank == m_entries[*found].next_rank && i < *found))
			found = i;
	}
	return found;
}

void playlist::start_pass(size_t first) {
	for (entry& e : m_entries) {
		e.rank = e.next_rank;
		e.next_rank = random_rank();
	}
	m_entries[first].rank = 0;
}

std::optional<size_t> playlist::previous() const {
	if (!m_current)
		return std::nullopt;
	std::optional<size_t> i = preceding();
	return i ? i : m_repeat ? last() : std::nullopt;
}

std::optional<size_t> playlist::following() const {
	std::optional<size_t> found;
	for (size_t i = 0; m_current && i < m_entries.size(); i++) {
		if (before(*m_current, i) && (!found || before(i, *found)))
			found = i;
	}
	return found;
}

std::optional<size_t> playlist::preceding() const {
	std::optional<size_t> found;
	for (size_t i = 0; m_current && i < m_entries.size(); i++) {
		if (before(i, *m_current) && (!found || before(*found, i)))
			found = i;
	}
	return found;
}

std::optional<size_t> playlist::first() const {
	std::optional<size_t> found;
	for (size_t i = 0; i < m_entries.size(); i++) {
		if (!found || before(i, *found))
			found = i;
	}
	return found;
}

std::optional<size_t> playlist::last() const {
	std::optional<size_t> found;
	for (size_t i = 0; i < m_entries.size(); i++) {
		if (!found || before(*found, i))
			found = i;
	}
	return found;
}

void playlist::set_shuffle(bool shuffle) {
	if (shuffle && !m_shuffle)
		shuffle_ranks();
	m_shuffle = shuffle;
}

void playlist::reorder(const std::vector<size_t>& old_indices) {
	std::vector<entry> entries;
	entries.reserve(old_indices.size());
	std::optional<size_t> current;
	for (size_t i = 0; i < old_indices.size(); i++) {
		if (old_indices[i] == m_current)
			current = i;
		entries.push_back(std::move(m_entries[old_indices[i]]));
	}
	m_entries = std::move(entries);
	m_current = current;
}

void playlist::shuffle_ranks() {
	for (size_t i = 0; i < m_entries.size(); i++) {
		m_entries[i].rank = i == m_current ? 0 : random_rank();
		m_entries[i].next_rank = random_rank();
	}
}

// Above 0, which is kept for the item that starts a pass
uint64_t playlist::random_rank() {
	return std::uniform_int_distribution<uint64_t>(1, std::numeric_limits<uint64_t>::max())(m_random);
}

uint64_t playlist::rank_after_current() {
	uint64_t low = m_current ? m_entries[*m_current].rank : 0;
	if (low == std::numeric_limits<uint64_t>::max())
		return low;
	return std::uniform_int_distribution<uint64_t>(low + 1, std::numeric_limits<uint64_t>::max())(m_random);
}

bool playlist::before(size_t a, size_t b) const {
	if (!m_shuffle)
		return a < b;
	uint64_t ra = m_entries[a].rank;
	uint64_t rb = m_entries[b].rank;
	return ra < rb || (ra == rb && a < b);
}

}
