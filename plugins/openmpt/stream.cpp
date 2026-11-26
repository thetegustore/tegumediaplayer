#include "openmpt/stream.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <iterator>

namespace tegu::openmpt {

std::optional<stream> stream::open(const std::vector<uint8_t>& bytes, int sub_track, const options& settings, std::string& error) {
	stream s;
	s.m_log = std::make_unique<std::ostringstream>();
	try {
		s.m_module = std::make_unique<::openmpt::module>(bytes, *s.m_log);
	} catch (const std::exception&) {
		error = "the file isn't a song libopenmpt can play, or it is cut short";
		return std::nullopt;
	}
	::openmpt::module& m = *s.m_module;

	// The song ends with its last row instead of fading out, so its duration is the audio's length
	m.ctl_set_text("play.at_end", "stop");
	s.m_rate = uint32_t(output_rates[std::clamp(settings.rate, 0, int(std::size(output_rates)) - 1)]);

	// The songs, each with its length
	int count = std::max(m.get_num_subsongs(), 1);
	if (count > 1) {
		std::vector<std::string> names = m.get_subsong_names();
		for (int i = 0; i < count; i++) {
			m.select_subsong(i);
			s.m_sub_songs.push_back({i < int(names.size()) ? names[i] : std::string(), m.get_duration_seconds()});
		}
	}
	sub_track = std::clamp(sub_track, 0, count - 1);
	m.select_subsong(sub_track);
	m.set_repeat_count(0);
	s.apply(settings);
	s.m_duration = m.get_duration_seconds();

	// Where the song's loop starts, which it returns to after its last row. Going there moves the
	// song, so it goes back to its start.
	m.set_position_order_row(m.get_restart_order(sub_track), m.get_restart_row(sub_track));
	s.m_loop_start = std::clamp(m.get_position_seconds(), 0.0, s.m_duration);
	m.select_subsong(sub_track);

	// What the file and the song say about themselves
	auto add = [&](std::vector<info_line>& lines, const char* name, const std::string& value) {
		if (!value.empty())
			lines.emplace_back(name, value);
	};
	std::string type = m.get_metadata("type_long");
	add(s.m_file_info, "Format", type.empty() ? m.get_metadata("type") : type);
	add(s.m_file_info, "Container", m.get_metadata("container_long"));
	add(s.m_file_info, "Tracker", m.get_metadata("tracker"));
	add(s.m_file_info, "Warnings", m.get_metadata("warnings"));
	add(s.m_tags, "Title", m.get_metadata("title"));
	add(s.m_tags, "Artist", m.get_metadata("artist"));
	add(s.m_tags, "Date", m.get_metadata("date"));
	add(s.m_tags, "Comments", m.get_metadata("message"));

	// What the song is made of
	s.m_info.emplace_back("Module channels", std::to_string(m.get_num_channels()));
	s.m_info.emplace_back("Orders", std::to_string(m.get_num_orders()));
	s.m_info.emplace_back("Patterns", std::to_string(m.get_num_patterns()));
	if (m.get_num_instruments() > 0)
		s.m_info.emplace_back("Instruments", std::to_string(m.get_num_instruments()));
	s.m_info.emplace_back("Samples", std::to_string(m.get_num_samples()));
	return s;
}

size_t stream::read(float* out, size_t frames, double& time) {
	// The module's position keeps counting through the loops, so the time goes back into the song
	time = m_module->get_position_seconds();
	double loop = m_duration - m_loop_start;
	if (time >= m_duration && loop > 0)
		time = m_loop_start + std::fmod(time - m_duration, loop);
	try {
		return m_module->read_interleaved_stereo(int32_t(m_rate), frames, out);
	} catch (const std::exception&) {
		return 0;
	}
}

void stream::seek(double seconds) {
	seconds = std::clamp(seconds, 0.0, m_duration);

	// The module goes to the first row that starts after the second. Asking for earlier seconds, by
	// more each time, finds the last row at or before it.
	double request = seconds;
	for (double step = 0.01;; step *= 2) {
		if (m_module->set_position_seconds(request) <= seconds || request <= 0)
			break;
		request = std::max(request - step, 0.0);
	}
}

void stream::set_repeat(bool repeat) {
	m_module->set_repeat_count(repeat ? -1 : 0);
}

void stream::apply(const options& settings) {
	::openmpt::module& m = *m_module;
	m.set_render_param(::openmpt::module::RENDER_INTERPOLATIONFILTER_LENGTH, interpolation_lengths[std::clamp(settings.interpolation, 0, int(std::size(interpolation_lengths)) - 1)]);
	m.set_render_param(::openmpt::module::RENDER_STEREOSEPARATION_PERCENT, int32_t(std::lround(std::clamp(settings.stereo_separation, 0.0f, 200.0f))));
	m.set_render_param(::openmpt::module::RENDER_VOLUMERAMPING_STRENGTH, settings.volume_ramping ? -1 : 0);
	m.ctl_set_boolean("render.resampler.emulate_amiga", settings.amiga_resampler);
}

}
