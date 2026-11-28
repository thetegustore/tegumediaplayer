// Reading the ambisonic description of a plugin's media message: the orders and encodings the player
// takes, and the ones it turns down

#include "plugins/plugin_media_info.hpp"

#include "support/check.hpp"
#include "support/run.hpp"

#include <optional>

using namespace tegu;

namespace {

ambisonic_format read(int order, int ordering, int normalization, bool extra_stereo, int channels) {
	message_writer w(msg::media);
	w.add_int(msg::media_field::sample_rate, 48000);
	w.add_int(msg::media_field::channels, channels);
	w.begin_record(msg::media_field::ambisonic);
	w.add_int(msg::ambisonic_field::order, order);
	w.add_int(msg::ambisonic_field::ordering, ordering);
	w.add_int(msg::ambisonic_field::normalization, normalization);
	w.add_bool(msg::ambisonic_field::extra_stereo, extra_stereo);
	w.end_record();
	std::optional<message_reader> m = message_reader::parse(w.bytes());
	CHECK(m.has_value());
	return m ? read_plugin_media(m->fields).ambisonic : ambisonic_format{};
}

void ambix_reads_at_each_order() {
	for (int order = 1; order <= 7; order++) {
		ambisonic_format f = read(order, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, false, (order + 1) * (order + 1));
		CHECK(f.active() && f.order == order);
	}
	ambisonic_format with_pair = read(1, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, true, 6);
	CHECK(with_pair.active() && with_pair.extra_stereo);
}

// Furse-Malham is defined up to third order, so a higher order with either of its parts is turned down
void furse_malham_reads_up_to_third_order() {
	for (int order = 1; order <= 3; order++)
		CHECK(read(order, TEGU_AMBISONIC_ORDER_FUMA, TEGU_AMBISONIC_NORM_FUMA, false, (order + 1) * (order + 1)).active());
	CHECK(!read(4, TEGU_AMBISONIC_ORDER_FUMA, TEGU_AMBISONIC_NORM_FUMA, false, 25).active());
	CHECK(!read(4, TEGU_AMBISONIC_ORDER_FUMA, TEGU_AMBISONIC_NORM_SN3D, false, 25).active());
	CHECK(!read(4, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_FUMA, false, 25).active());
}

void a_channel_count_that_doesnt_fit_is_turned_down() {
	CHECK(!read(1, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, false, 5).active());
	CHECK(!read(2, TEGU_AMBISONIC_ORDER_ACN, TEGU_AMBISONIC_NORM_SN3D, true, 9).active());
}

}

int main() {
	const test::test_case tests[] = {
		{"ambix_reads_at_each_order", ambix_reads_at_each_order},
		{"furse_malham_reads_up_to_third_order", furse_malham_reads_up_to_third_order},
		{"a_channel_count_that_doesnt_fit_is_turned_down", a_channel_count_that_doesnt_fit_is_turned_down},
	};
	return test::run_tests(tests);
}
