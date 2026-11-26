#pragma once

#include "openmpt/options.hpp"

#include <libopenmpt/libopenmpt.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace tegu::openmpt {

// A name and a UTF-8 value the plugin describes a song with
using info_line = std::pair<std::string, std::string>;

// One of the songs of a file that holds several
struct sub_song {
	std::string name; // empty when the file doesn't name it
	double seconds = 0;
};

// A song as the plugin streams it: blocks of audio with the time of the song they start at, and
// repeat through its loop
class stream {
public:
	// The song of the sub-track in the bytes of a module file, with the settings, or nothing after
	// setting the reason it can't play. A sub-track past the file's last plays the last.
	static std::optional<stream> open(const std::vector<uint8_t>& bytes, int sub_track, const options& settings, std::string& error);

	uint32_t sample_rate() const { return m_rate; }

	// Seconds from the start of the song to where its first time through ends
	double duration() const { return m_duration; }

	// The songs of the file, which is empty for a file of one
	const std::vector<sub_song>& sub_songs() const { return m_sub_songs; }

	// The song's text, such as its title, and what it is made of, such as its instruments
	const std::vector<info_line>& file_info() const { return m_file_info; }
	const std::vector<info_line>& tags() const { return m_tags; }
	const std::vector<info_line>& info() const { return m_info; }

	// Renders up to the frames into out as interleaved stereo and sets time to the second of the
	// song they start at. Returns how many it rendered, which is 0 only at the end. While repeat is
	// on, the song plays through its loop, and a song without a loop starts over.
	size_t read(float* out, size_t frames, double& time);

	// Goes to the last row that starts at or before the second of the song, which is at most its
	// duration
	void seek(double seconds);

	void set_repeat(bool repeat);

	// Plays with the settings, except the rate
	void apply(const options& settings);

private:
	stream() = default;

	std::unique_ptr<std::ostringstream> m_log; // what the module writes as it loads, which it holds a reference to
	std::unique_ptr<::openmpt::module> m_module;
	uint32_t m_rate = 0;
	double m_duration = 0;
	double m_loop_start = 0; // the second of the song that playback returns to after its end
	std::vector<sub_song> m_sub_songs;
	std::vector<info_line> m_file_info;
	std::vector<info_line> m_tags;
	std::vector<info_line> m_info;
};

}
