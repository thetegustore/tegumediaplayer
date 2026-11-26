// The playlist: which item plays next and before, with repeat and shuffle, and how adding, removing
// and moving items keeps the item that plays

#include "playlist/playlist.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace tegu;

namespace {

std::vector<playlist_item> items(std::initializer_list<const wchar_t*> names) {
	std::vector<playlist_item> out;
	for (const wchar_t* name : names)
		out.push_back({std::wstring(L"C:\\music\\") + name});
	return out;
}

std::wstring name_at(const playlist& list, size_t index) {
	return display_name(list[index]);
}

// The items in the order next() visits them from the current one until it stops
std::vector<size_t> play_order(playlist& list) {
	std::vector<size_t> order;
	if (list.current())
		order.push_back(*list.current());
	while (std::optional<size_t> next = list.next()) {
		if (order.size() > list.size())
			break;
		order.push_back(*next);
		list.set_current(*next);
	}
	return order;
}

void next_and_previous_go_through_the_list() {
	playlist list;
	list.assign(items({L"a.mp3", L"b.mp3", L"c.mp3"}));
	CHECK(!list.current());
	CHECK(list.next() == 0u);
	CHECK(!list.previous());
	list.set_current(1);
	CHECK(list.next() == 2u && list.previous() == 0u);
	list.set_current(2);
	CHECK(!list.next());
	CHECK(list.at_last());
}

void repeat_goes_around() {
	playlist list;
	list.assign(items({L"a.mp3", L"b.mp3"}), 1);
	list.set_repeat(true);
	CHECK(list.next() == 0u);
	CHECK(list.at_last());
	list.set_current(0);
	CHECK(list.previous() == 1u);
}

void an_empty_list_has_nothing_to_play() {
	playlist list;
	CHECK(!list.next() && !list.previous() && !list.at_last());
	list.set_current(0);
	CHECK(!list.current());
}

void inserting_before_the_current_item_keeps_it() {
	playlist list;
	list.assign(items({L"a.mp3", L"b.mp3"}), 1);
	list.insert(0, items({L"x.mp3", L"y.mp3"}));
	CHECK(list.size() == 4 && list.current() == 3u);
	CHECK(name_at(list, 0) == L"x.mp3" && name_at(list, 3) == L"b.mp3");
	list.insert(list.size(), items({L"z.mp3"}));
	CHECK(list.current() == 3u && name_at(list, 4) == L"z.mp3");
}

void removing_keeps_the_current_item_or_forgets_it() {
	playlist list;
	list.assign(items({L"a.mp3", L"b.mp3", L"c.mp3", L"d.mp3"}), 2);
	size_t before[] = {0, 1};
	list.remove(before);
	CHECK(list.size() == 2 && list.current() == 0u && name_at(list, 0) == L"c.mp3");
	size_t current[] = {0};
	list.remove(current);
	CHECK(list.size() == 1 && !list.current());
	CHECK(list.next() == 0u);
}

void moving_keeps_the_items_together_and_the_current_one() {
	playlist list;
	list.assign(items({L"a", L"b", L"c", L"d", L"e"}), 3);
	size_t moved[] = {1, 3};
	size_t first = list.move(moved, 5);
	CHECK(first == 3);
	std::wstring order;
	for (size_t i = 0; i < list.size(); i++)
		order += name_at(list, i);
	CHECK(order == L"acebd");
	CHECK(list.current() == 4u && name_at(list, 4) == L"d");

	size_t back[] = {3, 4};
	CHECK(list.move(back, 0) == 0);
	order.clear();
	for (size_t i = 0; i < list.size(); i++)
		order += name_at(list, i);
	CHECK(order == L"bdace");
	CHECK(list.current() == 1u);
}

// Every item at the location takes the length, and the title only where it has none
void details_go_to_each_item_at_the_location() {
	playlist list;
	list.assign({{L"C:\\a.mp3", L"Song", 61.0}, {L"C:\\b.mp3"}, {L"C:\\a.mp3"}});
	CHECK(list.take_details(L"C:\\a.mp3", L"Tag", 62.5));
	CHECK(list[0].title == L"Song" && list[0].duration == 62.5);
	CHECK(list[2].title == L"Tag" && list[2].duration == 62.5);
	CHECK(list[1].title.empty() && !list[1].duration);
	CHECK(!list.take_details(L"C:\\a.mp3", L"", std::nullopt));
	CHECK(!list.take_details(L"C:\\missing.mp3", L"X", 1.0));
}

// Items without a title or a length are asked about once, and complete ones never
// Changing the items makes the playlist unsaved, and playing, shuffling and taking up details don't
void changing_the_items_makes_it_unsaved() {
	playlist list(1);
	CHECK(list.saved());
	list.assign(items({L"a.mp3", L"b.mp3", L"c.mp3"}));
	CHECK(!list.saved());
	list.mark_saved();
	list.set_current(1);
	list.set_shuffle(true);
	list.take_details(L"C:\\music\\a.mp3", L"Song", 5.0);
	CHECK(list.saved());

	auto unsaved_after = [&](auto change) {
		list.mark_saved();
		change();
		return !list.saved();
	};
	size_t first[] = {0};
	CHECK(unsaved_after([&] { list.insert(0, items({L"d.mp3"})); }));
	CHECK(unsaved_after([&] { list.remove(first); }));
	CHECK(unsaved_after([&] { list.move(first, list.size()); }));
}

void details_are_asked_once() {
	playlist list;
	list.assign({{L"C:\\a.mp3", L"Song", 61.0}, {L"C:\\b.mp3", L"Only a title"}, {L"C:\\c.mp3"}});
	CHECK((list.ask_details() == std::vector<size_t>{1, 2}));
	CHECK(list.ask_details().empty());
	list.insert(0, items({L"d.mp3"}));
	CHECK(list.ask_details() == std::vector<size_t>{0});
}

void display_name_falls_back_to_the_file_name_or_the_url() {
	CHECK(display_name({L"C:\\music\\a b.mp3"}) == L"a b.mp3");
	CHECK(display_name({L"C:\\music\\a.mp3", L"Title"}) == L"Title");
	CHECK(display_name({L"http://example.com/stream"}) == L"http://example.com/stream");
}

void shuffle_plays_each_item_once_starting_with_the_current_one() {
	playlist list(42);
	std::vector<playlist_item> many;
	for (int i = 0; i < 50; i++)
		many.push_back({L"C:\\" + std::to_wstring(i) + L".mp3"});
	list.assign(many, 7);
	list.set_shuffle(true);
	std::vector<size_t> order = play_order(list);
	CHECK(order.size() == 50 && order.front() == 7);
	std::vector<size_t> sorted = order;
	std::sort(sorted.begin(), sorted.end());
	for (size_t i = 0; i < sorted.size(); i++)
		CHECK(sorted[i] == i);
	CHECK(!std::is_sorted(order.begin() + 1, order.end())); // 49 items in order would be 1 in 49!
}

// Whatever item playing starts on, every item plays in the pass
void the_item_playing_starts_on_begins_the_pass() {
	playlist list(5);
	std::vector<playlist_item> many;
	for (int i = 0; i < 20; i++)
		many.push_back({L"C:\\" + std::to_wstring(i) + L".mp3"});
	list.set_shuffle(true);
	list.assign(many);
	list.set_current(13);
	std::vector<size_t> order = play_order(list);
	CHECK(order.size() == 20 && order.front() == 13);
}

// With repeat, each pass plays every item once in an order of its own, and doesn't start with the
// item that ended the pass before
void each_pass_of_repeat_has_a_new_order() {
	playlist list(9);
	std::vector<playlist_item> many;
	for (int i = 0; i < 30; i++)
		many.push_back({L"C:\\" + std::to_wstring(i) + L".mp3"});
	list.assign(many, 0);
	list.set_shuffle(true);
	list.set_repeat(true);

	std::vector<size_t> played = {0};
	while (played.size() < 90) {
		list.set_current(*list.next());
		played.push_back(*list.current());
	}
	std::vector<std::vector<size_t>> passes;
	for (size_t start = 0; start < played.size(); start += 30)
		passes.emplace_back(played.begin() + ptrdiff_t(start), played.begin() + ptrdiff_t(start + 30));
	for (size_t p = 0; p < passes.size(); p++) {
		std::vector<size_t> sorted = passes[p];
		std::sort(sorted.begin(), sorted.end());
		for (size_t i = 0; i < sorted.size(); i++)
			CHECK(sorted[i] == i);
		if (p > 0) {
			CHECK(passes[p] != passes[p - 1]);
			CHECK(passes[p].front() != passes[p - 1].back());
		}
	}
}

void shuffle_goes_back_the_way_it_came() {
	playlist list(7);
	list.assign(items({L"a", L"b", L"c", L"d", L"e", L"f"}), 0);
	list.set_shuffle(true);
	std::vector<size_t> forward = play_order(list);
	for (size_t i = forward.size() - 1; i > 0; i--) {
		CHECK(list.current() == forward[i]);
		CHECK(list.previous() == forward[i - 1]);
		list.set_current(*list.previous());
	}
	CHECK(!list.previous());
}

void items_added_in_shuffle_play_later_in_the_pass() {
	playlist list(3);
	list.assign(items({L"a", L"b", L"c"}), 0);
	list.set_shuffle(true);
	list.set_current(*list.next());
	list.insert(list.size(), items({L"x", L"y", L"z"}));
	std::vector<size_t> rest = play_order(list);
	CHECK(rest.size() == 5); // the current one and the four not played yet
	for (size_t added : {size_t(3), size_t(4), size_t(5)})
		CHECK(std::find(rest.begin(), rest.end(), added) != rest.end());
}

// An item picked out of the order plays next after the one that played, so the rest still come
void a_picked_item_keeps_the_rest_of_the_pass() {
	playlist list(11);
	list.assign(items({L"a", L"b", L"c", L"d", L"e", L"f", L"g", L"h"}), 0);
	list.set_shuffle(true);
	std::vector<size_t> planned;
	{
		playlist copy = list;
		planned = play_order(copy);
	}
	size_t picked = planned.back();
	list.set_current(picked);
	std::vector<size_t> rest = play_order(list);
	CHECK(rest.size() == 7);
	CHECK(std::find(rest.begin(), rest.end(), size_t(0)) == rest.end());
}

}

int main() {
	const test::test_case tests[] = {
		{"next_and_previous_go_through_the_list", next_and_previous_go_through_the_list},
		{"repeat_goes_around", repeat_goes_around},
		{"an_empty_list_has_nothing_to_play", an_empty_list_has_nothing_to_play},
		{"inserting_before_the_current_item_keeps_it", inserting_before_the_current_item_keeps_it},
		{"removing_keeps_the_current_item_or_forgets_it", removing_keeps_the_current_item_or_forgets_it},
		{"moving_keeps_the_items_together_and_the_current_one", moving_keeps_the_items_together_and_the_current_one},
		{"details_go_to_each_item_at_the_location", details_go_to_each_item_at_the_location},
		{"changing_the_items_makes_it_unsaved", changing_the_items_makes_it_unsaved},
		{"details_are_asked_once", details_are_asked_once},
		{"display_name_falls_back_to_the_file_name_or_the_url", display_name_falls_back_to_the_file_name_or_the_url},
		{"shuffle_plays_each_item_once_starting_with_the_current_one", shuffle_plays_each_item_once_starting_with_the_current_one},
		{"the_item_playing_starts_on_begins_the_pass", the_item_playing_starts_on_begins_the_pass},
		{"each_pass_of_repeat_has_a_new_order", each_pass_of_repeat_has_a_new_order},
		{"shuffle_goes_back_the_way_it_came", shuffle_goes_back_the_way_it_came},
		{"items_added_in_shuffle_play_later_in_the_pass", items_added_in_shuffle_play_later_in_the_pass},
		{"a_picked_item_keeps_the_rest_of_the_pass", a_picked_item_keeps_the_rest_of_the_pass},
	};
	return test::run_tests(tests);
}
