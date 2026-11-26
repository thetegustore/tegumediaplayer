#include "pmd/stream.hpp"

#include "util/utf8.hpp"

#include "pch.h"
#include "PMD.h"

#include <algorithm>
#include <format>

namespace tegu::pmd {

namespace {

// The song's text is in the Japanese code page of Windows
constexpr unsigned song_text_code_page = 932;

// The folders the driver takes are at most this long, with a backslash added
constexpr size_t longest_folder = MAX_PATH - 2;

bool holds_drum_samples(const std::filesystem::path& folder) {
	std::error_code error;
	return std::filesystem::exists(folder / L"ym2608_adpcm_rom.bin", error) || std::filesystem::exists(folder / L"2608_bd.wav", error);
}

// Whether the offsets of the song's parts, from the byte after its version, are all inside it
bool parts_inside(const std::vector<uint8_t>& bytes) {
	const size_t table = bytes[1];
	if (bytes.size() <= table)
		return false;
	for (size_t i = 1; i < table; i += 2) {
		size_t offset = bytes[i] | size_t(bytes[i + 1]) << 8;
		if (offset + 1 >= bytes.size())
			return false;
	}
	return true;
}

}

stream::stream() : m_driver(std::make_unique<pmd_driver_t>()) {}
stream::stream(stream&&) noexcept = default;
stream& stream::operator=(stream&&) noexcept = default;
stream::~stream() = default;

std::optional<stream> stream::open(const std::vector<uint8_t>& bytes, const std::filesystem::path& song_folder,
	const std::filesystem::path& default_samples, const options& settings, std::string& error) {
	if (bytes.size() < 26 || !pmd_driver_t::IsPMD(bytes.data(), bytes.size()) || !parts_inside(bytes)) {
		error = "the file isn't a PMD song, or it is cut short";
		return std::nullopt;
	}

	std::filesystem::path samples = settings.samples && *settings.samples ? std::filesystem::path(from_utf8(settings.samples))
		: holds_drum_samples(song_folder) ? song_folder : default_samples;
	if (song_folder.native().size() > longest_folder || samples.native().size() > longest_folder) {
		error = "the song's folder or the folder of drum samples has too long a path";
		return std::nullopt;
	}

	stream s;
	pmd_driver_t& driver = *s.m_driver;
	if (!driver.Initialize(samples.c_str())) {
		error = "the driver can't start";
		return std::nullopt;
	}
	s.m_rate = uint32_t(synthesis_rates[std::clamp(settings.rate, 0, int(std::size(synthesis_rates)) - 1)]);
	driver.SetSampleRate(s.m_rate);
	std::vector<const wchar_t*> search_folders{song_folder.c_str(), samples.c_str()};
	driver.SetSearchPaths(search_folders);
	if (driver.Load(bytes.data(), bytes.size()) != ERR_SUCCESS) {
		error = "the driver can't load the song";
		return std::nullopt;
	}

	uint32_t ms = 0, loop_ms = 0, ticks = 0, loop_ticks = 0;
	if (!driver.GetLength(ms, loop_ms, ticks, loop_ticks) || ms == 0) {
		error = "the song's length can't be found";
		return std::nullopt;
	}
	s.m_first_end = uint64_t(ms) * s.m_rate / 1000;
	s.m_loop = uint64_t(std::min(loop_ms, ms)) * s.m_rate / 1000;

	// The song's text
	const char* fields[] = {"Title", "Composer", "Artist", "Memo"};
	for (int i = 0; i < int(std::size(fields)); i++) {
		char text[2048] = {};
		driver.GetMemo(bytes.data(), bytes.size(), i + 1, text, sizeof(text));
		if (*text)
			s.m_tags.emplace_back(fields[i], to_utf8(from_code_page(text, song_text_code_page)));
	}

	// What plays it
	s.m_info.emplace_back("PMD version", std::to_string(driver.GetVersion()));
	if (s.m_loop)
		s.m_info.emplace_back("Loop length", std::format("{} ms", loop_ms));
	s.m_info.emplace_back("Rhythm samples", driver.HasADPCMROM() ? "YM2608 ROM" : driver.HasPercussionSamples() ? "WAV" : "Missing");
	auto add_bank = [&](const char* type, const std::wstring& name, const std::wstring& path) {
		if (!name.empty())
			s.m_info.emplace_back(type, to_utf8(name) + (path.empty() ? " (missing)" : ""));
	};
	add_bank("PCM", driver.GetPCMFileName(), driver.GetPCMFilePath());
	add_bank("PPS", driver.GetPPSFileName(), driver.GetPPSFilePath());
	add_bank("PPZ 1", driver.GetPPZFileName(0), driver.GetPPZFilePath(0));
	add_bank("PPZ 2", driver.GetPPZFileName(1), driver.GetPPZFilePath(1));

	driver.UsePPSForDrums(settings.pps_drums);
	driver.UseSSGForDrums(settings.rhythm_with_ssg_drums); // what PMDWin calls playing the rhythm sounds with the SSG drums
	driver.Start();
	return s;
}

size_t stream::read(float* out, size_t frames, uint64_t& start) {
	if (m_frame >= m_first_end) {
		if (!m_repeat)
			return 0;
		if (m_loop) {
			m_frame = m_first_end - m_loop + (m_frame - m_first_end) % m_loop;
		} else {
			m_driver->Start();
			m_frame = 0;
		}
	}

	size_t count = size_t(std::min<uint64_t>(frames, m_first_end - m_frame));
	if (m_pcm.size() < count * 2)
		m_pcm.resize(count * 2);
	m_driver->Render(m_pcm.data(), count);
	for (size_t i = 0; i < count * 2; i++)
		out[i] = m_pcm[i] * (1.0f / 32768);
	start = m_frame;
	m_frame += count;
	return count;
}

void stream::seek(uint64_t frame) {
	m_frame = std::min(frame, m_first_end);
	m_driver->SetPosition(uint32_t(m_frame * 1000 / m_rate));
}

}
