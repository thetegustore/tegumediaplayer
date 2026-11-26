#pragma once

#include "vgm/options.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tegu::vgm {

// The most frames read renders at a time
inline constexpr size_t block_frames = 1024;

// A name and a UTF-8 value the plugin describes a song with
using info_line = std::pair<std::string, std::string>;

// A song of a VGM, S98, DRO or GYM file as the plugin streams it: blocks of audio with the time of
// the song they start at, and repeat through its loop
class stream {
public:
	// The song in the bytes of a file, which may be gzip-compressed, with the settings, or nothing
	// after setting the reason it can't play
	static std::optional<stream> open(std::vector<uint8_t> bytes, const options& settings, std::string& error);

	stream(stream&&) noexcept;
	stream& operator=(stream&&) noexcept;
	~stream();

	uint32_t sample_rate() const;

	// Seconds from the start of the song to where its first time through ends
	double duration() const;

	// The song's text, such as its title, and what it is made of, such as its sound chips
	const std::vector<info_line>& file_info() const;
	const std::vector<info_line>& tags() const;
	const std::vector<info_line>& info() const;

	// Renders up to the frames into out as interleaved stereo and sets time to the second the first
	// of them is at. While repeat is on, the song plays through its loop without a gap and time goes
	// back to the loop start, and a song without a loop starts over. Returns how many frames it
	// rendered, which is 0 only at the end.
	size_t read(float* out, size_t frames, double& time);

	// Goes to the second, as time counts it
	void seek(double seconds);

	void set_repeat(bool repeat);

private:
	struct state;
	explicit stream(std::unique_ptr<state> s);

	std::unique_ptr<state> m_state;
};

}
