#pragma once

#include "pmd/options.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class pmd_driver_t;

namespace tegu::pmd {

// A name and a UTF-8 value the plugin describes a song with
using info_line = std::pair<std::string, std::string>;

// A PMD song as the plugin streams it: blocks of audio with the frames of the song they start at,
// and repeat through its loop
class stream {
public:
	// The song in the bytes of a PMD file, with the settings, or nothing after setting the reason it
	// can't play. The YM2608's drum samples come from the folder the settings name, or else from the
	// song's folder when it holds them, or else from the default folder. PCM banks come from the
	// song's folder or from the folder of drum samples.
	static std::optional<stream> open(const std::vector<uint8_t>& bytes, const std::filesystem::path& song_folder,
		const std::filesystem::path& default_samples, const options& settings, std::string& error);

	stream(stream&&) noexcept;
	stream& operator=(stream&&) noexcept;
	~stream();

	uint32_t sample_rate() const { return m_rate; }

	// Frames from the start of the song to where its first time through ends
	uint64_t length() const { return m_first_end; }

	// The song's text, such as its title, and what plays it, such as its PCM banks
	const std::vector<info_line>& tags() const { return m_tags; }
	const std::vector<info_line>& info() const { return m_info; }

	// Renders up to the frames into out as interleaved stereo and sets start to the frame of the
	// song they start at. Returns how many it rendered, which is 0 only at the end. While repeat is
	// on, the song plays through its loop, and a song without a loop starts over.
	size_t read(float* out, size_t frames, uint64_t& start);

	// Goes to the frame of the song, which is at most its length
	void seek(uint64_t frame);

	void set_repeat(bool repeat) { m_repeat = repeat; }

private:
	stream();

	std::unique_ptr<pmd_driver_t> m_driver;
	uint32_t m_rate = 0;
	uint64_t m_frame = 0;      // the frame of the song the next block starts at
	uint64_t m_first_end = 0;  // where the first time through the song ends
	uint64_t m_loop = 0;       // the length of its loop, or 0 for a song without one
	bool m_repeat = false;
	std::vector<int16_t> m_pcm; // what the driver renders
	std::vector<info_line> m_tags;
	std::vector<info_line> m_info;
};

}
