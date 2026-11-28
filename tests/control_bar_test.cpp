// Mouse input on the control bar, both what it acts on and what it leaves alone. The bar lives in a
// hidden window and gets its messages sent directly.

#include "app/control_bar.hpp"
#include "support/check.hpp"
#include "support/run.hpp"

#include <cmath>
#include <vector>

using namespace tegu;
using part = control_bar::part;
using area = control_bar::area;

namespace {

constexpr int bar_width = 640;

struct seek_call {
	double seconds;
	bool done;
};

// A control bar in a hidden window that records its callbacks
struct fixture {
	HWND parent = nullptr;
	control_bar bar;
	int toggles = 0;
	int mutes = 0;
	int repeats = 0;
	int shuffles = 0;
	int playlists = 0;
	int previous_items = 0;
	int next_items = 0;
	int fullscreens = 0;
	int duration_toggles = 0;
	std::vector<seek_call> seeks;
	std::vector<float> volumes;
	std::vector<double> speeds;

	explicit fixture(const control_bar::state& st) {
		parent = CreateWindowExW(0, L"STATIC", nullptr, WS_POPUP, 0, 0, bar_width, 100, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
		control_bar::callbacks cb;
		cb.toggle_pause = [this] { toggles++; };
		cb.toggle_mute = [this] { mutes++; };
		cb.seek = [this](double seconds, bool done) { seeks.push_back({seconds, done}); };
		cb.volume = [this](float volume) { volumes.push_back(volume); };
		cb.speed = [this](double speed) { speeds.push_back(speed); };
		cb.cycle_repeat = [this] { repeats++; };
		cb.toggle_shuffle = [this] { shuffles++; };
		cb.toggle_playlist = [this] { playlists++; };
		cb.previous_item = [this] { previous_items++; };
		cb.next_item = [this] { next_items++; };
		cb.toggle_fullscreen = [this] { fullscreens++; };
		cb.toggle_remaining_time = [this] { duration_toggles++; };
		bar.create(GetModuleHandleW(nullptr), parent, std::move(cb));
		SetWindowPos(bar.hwnd(), nullptr, 0, 0, bar_width, bar.height(), SWP_NOZORDER | SWP_NOACTIVATE);
		bar.set_state(st);
	}

	~fixture() { DestroyWindow(parent); }

	void send(UINT msg, POINT pt) { SendMessageW(bar.hwnd(), msg, msg == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(pt.x, pt.y)); }
	void click(POINT pt) {
		send(WM_LBUTTONDOWN, pt);
		send(WM_LBUTTONUP, pt);
	}

	// No callback other than the ones a test expects
	bool no_buttons() const {
		return toggles == 0 && mutes == 0 && repeats == 0 && shuffles == 0 && playlists == 0 && previous_items == 0 && next_items == 0 && fullscreens == 0 && duration_toggles == 0 &&
			speeds.empty();
	}

	HWND speed_box() const { return GetDlgItem(bar.hwnd(), control_bar::speed_box_id); }
	std::wstring speed_text() const {
		wchar_t text[64] = {};
		GetWindowTextW(speed_box(), text, 64);
		return text;
	}
	// Types the text into the speed box and presses the key there
	void type_speed(const wchar_t* text, WPARAM key) {
		SetWindowTextW(speed_box(), text);
		SendMessageW(speed_box(), WM_KEYDOWN, key, 0);
	}

	RECT rect(part p) const { return bar.part_rect(p); }
	POINT middle(part p) const {
		RECT r = rect(p);
		return {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
	}
	POINT at(part p, int x) const { return {x, middle(p).y}; }
};

control_bar::state playing_state() {
	control_bar::state st;
	st.has_media = true;
	st.paused = false;
	st.position = 10;
	st.duration = 100;
	return st;
}

void parts_fit_in_the_bar_without_overlapping() {
	fixture f(playing_state());
	RECT bar = {0, 0, bar_width, f.bar.height()};
	RECT box;
	GetWindowRect(f.speed_box(), &box);
	MapWindowPoints(nullptr, f.bar.hwnd(), reinterpret_cast<POINT*>(&box), 2);
	part parts[] = {part::play, part::previous, part::next, part::fullscreen, part::repeat, part::shuffle, part::playlist, part::mute, part::volume, part::seek, part::elapsed, part::duration,
		part::speed};
	std::vector<RECT> rects;
	for (part p : parts)
		rects.push_back(f.rect(p));
	rects.push_back(box);
	for (size_t a = 0; a < rects.size(); a++) {
		RECT inside;
		CHECK(rects[a].right > rects[a].left && rects[a].bottom > rects[a].top);
		CHECK(IntersectRect(&inside, &rects[a], &bar) && EqualRect(&inside, &rects[a]));
		for (size_t b = 0; b < rects.size(); b++) {
			if (a != b)
				CHECK(!IntersectRect(&inside, &rects[a], &rects[b]));
		}
	}
}

void play_button_toggles_pause_on_release() {
	fixture f(playing_state());
	f.send(WM_LBUTTONDOWN, f.middle(part::play));
	CHECK(f.toggles == 0);
	f.send(WM_LBUTTONUP, f.middle(part::play));
	CHECK(f.toggles == 1);
	CHECK(f.seeks.empty() && f.volumes.empty() && f.mutes == 0);
}

void releasing_off_the_button_does_nothing() {
	fixture f(playing_state());
	f.send(WM_LBUTTONDOWN, f.middle(part::play));
	f.send(WM_MOUSEMOVE, f.middle(part::repeat));
	f.send(WM_LBUTTONUP, f.middle(part::repeat));
	CHECK(f.no_buttons());
	CHECK(GetCapture() != f.bar.hwnd());
}

void play_button_without_media_does_nothing() {
	fixture f(control_bar::state{});
	f.click(f.middle(part::play));
	CHECK(f.toggles == 0);
}

void seek_drag_reports_each_move_then_the_release() {
	fixture f(playing_state());
	POINT start = f.middle(part::seek);
	f.send(WM_LBUTTONDOWN, start);
	f.send(WM_MOUSEMOVE, {start.x + 20, start.y});
	f.send(WM_MOUSEMOVE, {start.x + 40, start.y});
	f.send(WM_LBUTTONUP, {start.x + 40, start.y});

	CHECK(f.seeks.size() == 3);
	if (f.seeks.size() == 3) {
		CHECK(!f.seeks[0].done && !f.seeks[1].done && f.seeks[2].done);
		CHECK(f.seeks[0].seconds < f.seeks[1].seconds);
		CHECK(f.seeks[1].seconds == f.seeks[2].seconds);
		CHECK(f.seeks[0].seconds > 0 && f.seeks[2].seconds < 100);
	}
	CHECK(f.toggles == 0 && f.volumes.empty());
}

void seek_click_sends_one_exact_seek() {
	fixture f(playing_state());
	f.click(f.middle(part::seek));
	CHECK(f.seeks.size() == 1);
	if (f.seeks.size() == 1)
		CHECK(f.seeks[0].done && f.seeks[0].seconds > 0 && f.seeks[0].seconds < 100);
}

void seek_bar_without_duration_does_nothing() {
	control_bar::state st = playing_state();
	st.duration = NAN;
	fixture f(st);
	POINT start = f.middle(part::seek);
	f.send(WM_LBUTTONDOWN, start);
	f.send(WM_MOUSEMOVE, {start.x + 40, start.y});
	f.send(WM_LBUTTONUP, {start.x + 40, start.y});
	CHECK(f.seeks.empty() && f.volumes.empty());
	CHECK(GetCapture() != f.bar.hwnd());
}

void below_the_seek_bar_does_not_seek() {
	fixture f(playing_state());
	// In the button row, left of mute where no part is, and under the seek bar
	RECT mute = f.rect(part::mute);
	POINT below = {mute.left - 4, (mute.top + mute.bottom) / 2};
	CHECK(below.x > f.rect(part::seek).left && below.x < f.rect(part::seek).right);
	f.click(below);
	CHECK(f.seeks.empty() && f.volumes.empty() && f.no_buttons());
}

void time_text_does_nothing() {
	fixture f(playing_state());
	f.click(f.middle(part::elapsed));
	CHECK(f.no_buttons() && f.seeks.empty() && f.volumes.empty());
}

void duration_click_toggles_the_time_left() {
	fixture f(playing_state());
	f.click(f.middle(part::duration));
	CHECK(f.duration_toggles == 1);
	CHECK(f.toggles == 0 && f.repeats == 0 && f.seeks.empty() && f.volumes.empty());
}

void duration_without_media_does_nothing() {
	fixture f(control_bar::state{});
	f.click(f.middle(part::duration));
	CHECK(f.no_buttons());
}

void mute_button_toggles_mute() {
	fixture f(playing_state());
	f.click(f.middle(part::mute));
	CHECK(f.mutes == 1);
	CHECK(f.toggles == 0 && f.repeats == 0 && f.fullscreens == 0 && f.volumes.empty());
}

void repeat_button_cycles_repeat() {
	fixture f(playing_state());
	f.click(f.middle(part::repeat));
	CHECK(f.repeats == 1);
	CHECK(f.toggles == 0 && f.mutes == 0 && f.fullscreens == 0 && f.seeks.empty());
}

void fullscreen_button_toggles_fullscreen() {
	fixture f(playing_state());
	f.click(f.middle(part::fullscreen));
	CHECK(f.fullscreens == 1);
	CHECK(f.toggles == 0 && f.mutes == 0 && f.repeats == 0 && f.volumes.empty());
}

void shuffle_and_playlist_buttons_toggle() {
	fixture f(control_bar::state{});
	f.click(f.middle(part::shuffle));
	CHECK(f.shuffles == 1 && f.playlists == 0);
	f.click(f.middle(part::playlist));
	CHECK(f.shuffles == 1 && f.playlists == 1);
	CHECK(f.toggles == 0 && f.repeats == 0 && f.fullscreens == 0);
}

void previous_and_next_act_only_with_items_there() {
	fixture f(playing_state());
	f.click(f.middle(part::previous));
	f.click(f.middle(part::next));
	CHECK(f.no_buttons());

	control_bar::state st = playing_state();
	st.has_previous = true;
	st.has_next = true;
	f.bar.set_state(st);
	f.click(f.middle(part::previous));
	CHECK(f.previous_items == 1 && f.next_items == 0);
	f.click(f.middle(part::next));
	CHECK(f.previous_items == 1 && f.next_items == 1);
	CHECK(f.toggles == 0 && f.seeks.empty());
}

// Without a file, play starts the playlist
void play_without_media_starts_a_playlist() {
	control_bar::state st;
	st.has_items = true;
	fixture f(st);
	f.click(f.middle(part::play));
	CHECK(f.toggles == 1);
}

void repeat_and_fullscreen_work_without_media() {
	fixture f(control_bar::state{});
	f.click(f.middle(part::repeat));
	f.click(f.middle(part::fullscreen));
	CHECK(f.repeats == 1 && f.fullscreens == 1);
}

void volume_drag_sets_volume_and_keeps_it_while_dragging() {
	fixture f(playing_state());
	RECT meter = f.rect(part::volume);
	f.send(WM_LBUTTONDOWN, f.at(part::volume, meter.left));
	CHECK(!f.volumes.empty() && f.volumes.back() == 0.0f);

	// A state update during the drag doesn't move the handle back
	f.bar.set_state(playing_state());
	f.send(WM_MOUSEMOVE, f.at(part::volume, meter.right));
	f.send(WM_LBUTTONUP, f.at(part::volume, meter.right));
	CHECK(f.volumes.back() == 1.0f);
	CHECK(f.seeks.empty() && f.toggles == 0);
}

void volume_click_stays_within_100_percent() {
	control_bar::state st = playing_state();
	st.volume = 1.5f;
	fixture f(st);
	f.click(f.at(part::volume, f.rect(part::volume).right - 1));
	CHECK(f.volumes.size() == 2);
	for (float volume : f.volumes)
		CHECK(volume > 0.9f && volume <= 1.0f);
	CHECK(f.fullscreens == 0);
}

void volume_drag_past_the_meter_goes_above_100_percent() {
	fixture f(playing_state());
	RECT meter = f.rect(part::volume);
	int width = meter.right - meter.left;
	f.send(WM_LBUTTONDOWN, f.at(part::volume, meter.right - 1));
	f.send(WM_MOUSEMOVE, f.at(part::volume, meter.right + width / 2));
	f.send(WM_LBUTTONUP, f.at(part::volume, meter.right + width / 2));
	CHECK(f.volumes.back() == 1.5f);
	CHECK(f.seeks.empty() && f.no_buttons());
}

void volume_area_covers_the_meter() {
	fixture f(playing_state());
	RECT meter = f.rect(part::volume);
	CHECK(f.bar.area_at({meter.left, f.middle(part::volume).y}) == area::volume);
	CHECK(f.bar.area_at({meter.right - 1, meter.top}) == area::volume);
	CHECK(f.bar.area_at(f.middle(part::mute)) != area::volume);
	CHECK(f.bar.area_at(f.middle(part::seek)) != area::volume);
	CHECK(f.bar.area_at(f.middle(part::duration)) != area::volume);
}

void seek_and_speed_areas_cover_their_sliders() {
	fixture f(playing_state());
	RECT seek = f.rect(part::seek);
	RECT speed = f.rect(part::speed);
	CHECK(f.bar.area_at(f.middle(part::seek)) == area::seek);
	CHECK(f.bar.area_at(f.at(part::seek, seek.left)) == area::seek);
	CHECK(f.bar.area_at(f.at(part::seek, seek.right - 1)) == area::seek);
	CHECK(f.bar.area_at(f.middle(part::speed)) == area::speed);
	CHECK(f.bar.area_at(f.at(part::speed, speed.left)) == area::speed);
	CHECK(f.bar.area_at(f.at(part::speed, speed.right - 1)) == area::speed);
}

// The buttons, the times and the space between the controls take neither the wheel nor the arrows
void the_rest_of_the_bar_is_blank() {
	fixture f(playing_state());
	for (part p : {part::play, part::previous, part::next, part::fullscreen, part::repeat, part::shuffle, part::playlist, part::mute, part::elapsed, part::duration})
		CHECK(f.bar.area_at(f.middle(p)) == area::blank);
	RECT mute = f.rect(part::mute);
	CHECK(f.bar.area_at({mute.left - 4, (mute.top + mute.bottom) / 2}) == area::blank);
}

void mouse_move_without_a_drag_does_nothing() {
	fixture f(playing_state());
	f.send(WM_MOUSEMOVE, f.middle(part::seek));
	f.send(WM_LBUTTONUP, f.middle(part::seek));
	CHECK(f.seeks.empty() && f.volumes.empty() && f.no_buttons());
}

// The slider goes from the slowest speed at its left end to 3 at its right end, in hundredths
void speed_drag_sets_the_speed() {
	fixture f(playing_state());
	RECT slider = f.rect(part::speed);
	int width = slider.right - slider.left;
	f.send(WM_LBUTTONDOWN, f.at(part::speed, slider.left));
	f.send(WM_MOUSEMOVE, f.at(part::speed, slider.left + width / 2));
	f.send(WM_MOUSEMOVE, f.at(part::speed, slider.right));
	f.send(WM_LBUTTONUP, f.at(part::speed, slider.right));
	CHECK(f.speeds == std::vector<double>({0.01, 1.5, 3}));
	CHECK(f.speed_text() == L"3");
	CHECK(f.seeks.empty() && f.volumes.empty() && f.toggles == 0);
}

// A notch at each half takes the thumb near it, and between them the speed follows the pointer
void speed_notches_take_the_thumb() {
	control_bar::state st = playing_state();
	st.speed = 2;
	fixture f(st);
	RECT slider = f.rect(part::speed);
	int one = slider.left + (slider.right - slider.left) / 3;
	f.click(f.at(part::speed, one + 2));
	f.click(f.at(part::speed, one - 2));
	f.click(f.at(part::speed, one + (slider.right - slider.left) / 12));
	CHECK(f.speeds.size() == 2);
	if (f.speeds.size() == 2)
		CHECK(f.speeds[0] == 1 && f.speeds[1] > 1.1 && f.speeds[1] < 1.4);
}

// As with the volume, a press stays within the range, and only dragging past the end goes higher
void speed_drag_past_the_slider_goes_above_its_range() {
	fixture f(playing_state());
	RECT slider = f.rect(part::speed);
	int width = slider.right - slider.left;
	f.send(WM_LBUTTONDOWN, f.at(part::speed, slider.right + 4));
	CHECK(f.speeds == std::vector<double>({3}));
	f.send(WM_MOUSEMOVE, f.at(part::speed, slider.right + width));
	f.send(WM_LBUTTONUP, f.at(part::speed, slider.right + width));
	CHECK(f.speeds.back() == 6);
	CHECK(f.volumes.empty() && f.seeks.empty());
}

void a_typed_speed_needs_no_slider_range() {
	fixture f(playing_state());
	f.type_speed(L"7.5", VK_RETURN);
	f.type_speed(L" 0.01 ", VK_RETURN);
	CHECK(f.speeds == std::vector<double>({7.5, 0.01}));
	CHECK(f.speed_text() == L"0.01");
}

void text_that_is_no_speed_puts_the_speed_back() {
	fixture f(playing_state());
	for (const wchar_t* text : {L"0", L"-2", L"fast", L""}) {
		f.type_speed(text, VK_RETURN);
		CHECK(f.speed_text() == L"1");
	}
	f.type_speed(L"3", VK_ESCAPE);
	CHECK(f.speed_text() == L"1");
	CHECK(f.speeds.empty());
}

void the_speed_box_shows_the_players_speed() {
	fixture f(playing_state());
	control_bar::state st = playing_state();
	st.speed = 1.0594630943592953;
	f.bar.set_state(st);
	CHECK(f.speed_text() == L"1.0594630943592953");
	CHECK(f.speeds.empty());
}

}

int main() {
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const test::test_case tests[] = {
		{"parts_fit_in_the_bar_without_overlapping", parts_fit_in_the_bar_without_overlapping},
		{"play_button_toggles_pause_on_release", play_button_toggles_pause_on_release},
		{"releasing_off_the_button_does_nothing", releasing_off_the_button_does_nothing},
		{"play_button_without_media_does_nothing", play_button_without_media_does_nothing},
		{"seek_drag_reports_each_move_then_the_release", seek_drag_reports_each_move_then_the_release},
		{"seek_click_sends_one_exact_seek", seek_click_sends_one_exact_seek},
		{"seek_bar_without_duration_does_nothing", seek_bar_without_duration_does_nothing},
		{"below_the_seek_bar_does_not_seek", below_the_seek_bar_does_not_seek},
		{"time_text_does_nothing", time_text_does_nothing},
		{"duration_click_toggles_the_time_left", duration_click_toggles_the_time_left},
		{"duration_without_media_does_nothing", duration_without_media_does_nothing},
		{"mute_button_toggles_mute", mute_button_toggles_mute},
		{"repeat_button_cycles_repeat", repeat_button_cycles_repeat},
		{"fullscreen_button_toggles_fullscreen", fullscreen_button_toggles_fullscreen},
		{"repeat_and_fullscreen_work_without_media", repeat_and_fullscreen_work_without_media},
		{"shuffle_and_playlist_buttons_toggle", shuffle_and_playlist_buttons_toggle},
		{"previous_and_next_act_only_with_items_there", previous_and_next_act_only_with_items_there},
		{"play_without_media_starts_a_playlist", play_without_media_starts_a_playlist},
		{"volume_drag_sets_volume_and_keeps_it_while_dragging", volume_drag_sets_volume_and_keeps_it_while_dragging},
		{"volume_click_stays_within_100_percent", volume_click_stays_within_100_percent},
		{"volume_drag_past_the_meter_goes_above_100_percent", volume_drag_past_the_meter_goes_above_100_percent},
		{"volume_area_covers_the_meter", volume_area_covers_the_meter},
		{"seek_and_speed_areas_cover_their_sliders", seek_and_speed_areas_cover_their_sliders},
		{"the_rest_of_the_bar_is_blank", the_rest_of_the_bar_is_blank},
		{"mouse_move_without_a_drag_does_nothing", mouse_move_without_a_drag_does_nothing},
		{"speed_drag_sets_the_speed", speed_drag_sets_the_speed},
		{"speed_notches_take_the_thumb", speed_notches_take_the_thumb},
		{"speed_drag_past_the_slider_goes_above_its_range", speed_drag_past_the_slider_goes_above_its_range},
		{"a_typed_speed_needs_no_slider_range", a_typed_speed_needs_no_slider_range},
		{"text_that_is_no_speed_puts_the_speed_back", text_that_is_no_speed_puts_the_speed_back},
		{"the_speed_box_shows_the_players_speed", the_speed_box_shows_the_players_speed},
	};
	return test::run_tests(tests);
}
