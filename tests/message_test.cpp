// Writing and reading the messages between the player and plugins, and how a reader treats fields
// and messages it doesn't expect

#include "support/check.hpp"
#include "support/run.hpp"

#include <tegu/abi.h>
#include <tegu/message.h>

#include <string_view>
#include <vector>

using namespace tegu;

namespace {

std::vector<uint8_t> bytes(std::string_view text) {
	return {text.begin(), text.end()};
}

void values_read_back_as_written() {
	int pointee = 0;
	message_writer w(42);
	w.add_bool(1, true);
	w.add_int(2, -5000000000);
	w.add_number(3, 0.1);
	w.add_text(4, "text");
	w.add_bytes(5, bytes("\x01\x02"));
	w.add_pointer(6, &pointee);
	w.begin_record(7);
	w.add_text(1, "inside");
	w.end_record();
	w.add_text(8, "after the record");

	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m && m->type == 42);
	if (!m)
		return;
	const record_reader& f = m->fields;
	CHECK(f.get_bool(1) == true);
	CHECK(f.get_int(2) == -5000000000);
	CHECK(f.get_number(3) == 0.1);
	CHECK(f.get_text(4) == "text");
	CHECK(f.get_bytes(5) && std::vector<uint8_t>(f.get_bytes(5)->begin(), f.get_bytes(5)->end()) == bytes("\x01\x02"));
	CHECK(f.get_pointer(6) == &pointee);
	std::optional<record_reader> record = f.get_record(7);
	CHECK(record && record->get_text(1) == "inside");
	CHECK(f.get_text(8) == "after the record");
}

// A field the reader doesn't know is stepped over, and the fields after it still read
void skips_fields_it_doesnt_know() {
	message_writer w(1);
	w.add_text(900, "from a later version");
	w.begin_record(901);
	w.add_int(1, 7);
	w.end_record();
	w.add_int(1, 3);
	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m && m->fields.get_int(1) == 3);
}

// A field of another type than the reader expects counts as missing, so its default applies
void a_field_of_another_type_is_missing() {
	message_writer w(1);
	w.add_text(1, "3");
	w.add_int(2, 1);
	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m.has_value());
	if (!m)
		return;
	CHECK(!m->fields.get_int(1) && m->fields.get_text(1) == "3");
	CHECK(!m->fields.get_bool(2) && !m->fields.get_number(2) && !m->fields.get_text(2) && !m->fields.get_record(2));
	CHECK(m->fields.get_pointer(2) == nullptr);
}

// A value whose length doesn't fit its type counts as missing
void a_value_of_the_wrong_length_is_missing() {
	message_writer w(1);
	w.add_int(1, 5);
	std::vector<uint8_t> message = w.bytes();
	message[message_header_size + 2] = uint8_t(value_type::boolean);
	std::optional<message_reader> m = message_reader::parse(message);
	CHECK(m && !m->fields.get_bool(1) && !m->fields.get_int(1));
}

// Every field that comes more than once is visited in order, and the getters take the first
void repeated_fields_are_all_visited() {
	message_writer w(1);
	w.add_text(1, "a");
	w.add_int(1, 9);
	w.add_text(1, "b");
	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m.has_value());
	if (!m)
		return;
	std::vector<std::string_view> texts;
	m->fields.each(1, value_type::text, [&](const field_view& f) { texts.push_back(record_reader::text_of(f)); });
	CHECK((texts == std::vector<std::string_view>{"a", "b"}));
	CHECK(m->fields.get_text(1) == "a");
}

// Bytes that don't hold a whole message, or whose fields run past their end, don't parse
void rejects_damaged_bytes() {
	message_writer w(1);
	w.add_text(1, "some text");
	std::vector<uint8_t> message = w.bytes();
	for (size_t size = 0; size < message.size(); size++)
		CHECK(!message_reader::parse(std::span<const uint8_t>(message).first(size)));

	std::vector<uint8_t> long_field = message;
	long_field[message_header_size + 4] = 200;
	CHECK(!message_reader::parse(long_field));

	// A record whose fields don't fit it reads as missing, while the rest of the message reads
	message_writer r(1);
	r.begin_record(1);
	r.add_int(1, 1);
	r.end_record();
	r.add_int(2, 2);
	std::vector<uint8_t> damaged = r.bytes();
	damaged[message_header_size + field_header_size + 4] = 9;
	std::optional<message_reader> m = message_reader::parse(damaged);
	CHECK(m && !m->fields.get_record(1) && m->fields.get_int(2) == 2);
}

// A message holds only its own fields, so bytes after it are left for the next one
void reads_only_its_own_fields() {
	message_writer first(1);
	first.add_int(1, 1);
	message_writer second(2);
	second.add_int(1, 2);
	std::vector<uint8_t> both = first.bytes();
	both.insert(both.end(), second.bytes().begin(), second.bytes().end());
	std::optional<message_reader> m = message_reader::parse(both);
	CHECK(m && m->type == 1 && m->fields.bytes().size() == first.bytes().size() - message_header_size);
}

// A media message with the video_format record and the rotation, read by code that knows only the
// fields before them, gives what it gave without them
void a_media_message_with_new_fields_reads_with_the_old_ones() {
	namespace f = msg::media_field;
	message_writer w(msg::media);
	w.add_number(f::duration, 2.5);
	w.add_int(f::width, 64);
	w.add_int(f::height, 36);
	w.add_int(f::pixel_format, TEGU_PIXELS_I420);
	w.begin_record(f::video_format);
	w.add_int(msg::video_format_field::layout, TEGU_LAYOUT_PLANAR);
	w.add_int(msg::video_format_field::chroma_shift_x, 1);
	w.add_int(msg::video_format_field::chroma_shift_y, 1);
	w.end_record();
	w.add_int(f::rotation, 1);
	w.add_number(f::frame_rate, 25);
	w.add_int(f::sub_track_count, 3);

	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m && m->type == msg::media);
	if (!m)
		return;
	const record_reader& old = m->fields;
	CHECK(old.get_number(f::duration) == 2.5);
	CHECK(old.get_int(f::width) == 64 && old.get_int(f::height) == 36);
	CHECK(old.get_int(f::pixel_format) == TEGU_PIXELS_I420);
	CHECK(old.get_number(f::frame_rate) == 25);
	CHECK(old.get_int(f::sub_track_count) == 3);
	CHECK(!old.get_int(f::channels));
}

// The records of a frame_info message read back, and a value it leaves out is missing
void frame_info_records_read_back() {
	message_writer w(msg::frame_info);
	w.add_int(msg::frame_info_field::chroma_location, 3);
	w.begin_record(msg::frame_info_field::content_light);
	w.add_int(msg::content_light_field::max_cll, 1000);
	w.end_record();
	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m && m->type == msg::frame_info);
	std::optional<record_reader> light = m ? m->fields.get_record(msg::frame_info_field::content_light) : std::nullopt;
	CHECK(light && light->get_int(msg::content_light_field::max_cll) == 1000);
	CHECK(light && !light->get_int(msg::content_light_field::max_fall));
}

// The writer works at compile time, as the info section's messages need
constexpr size_t compile_time_size() {
	message_writer w(1);
	w.add_text(1, "name");
	w.begin_record(2);
	w.add_int(1, 1);
	w.end_record();
	return w.bytes().size();
}
static_assert(compile_time_size() == message_header_size + field_header_size + 4 + field_header_size + field_header_size + 8);

}

int main() {
	const test::test_case tests[] = {
		{"values_read_back_as_written", values_read_back_as_written},
		{"skips_fields_it_doesnt_know", skips_fields_it_doesnt_know},
		{"a_field_of_another_type_is_missing", a_field_of_another_type_is_missing},
		{"a_value_of_the_wrong_length_is_missing", a_value_of_the_wrong_length_is_missing},
		{"repeated_fields_are_all_visited", repeated_fields_are_all_visited},
		{"rejects_damaged_bytes", rejects_damaged_bytes},
		{"reads_only_its_own_fields", reads_only_its_own_fields},
		{"a_media_message_with_new_fields_reads_with_the_old_ones", a_media_message_with_new_fields_reads_with_the_old_ones},
		{"frame_info_records_read_back", frame_info_records_read_back},
	};
	return test::run_tests(tests);
}
