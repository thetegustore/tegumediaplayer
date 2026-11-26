#include "vgm/stream.hpp"

#include <player/droplayer.hpp>
#include <player/gymplayer.hpp>
#include <player/playera.hpp>
#include <player/s98player.hpp>
#include <player/vgmplayer.hpp>
#include <emu/SoundEmu.h>
#include <utils/DataLoader.h>
#include <utils/MemoryLoader.h>

#include <algorithm>
#include <format>
#include <iterator>

namespace tegu::vgm {

namespace {

// libvgm's tag names and what the plugin shows them as
constexpr std::pair<const char*, const char*> tag_names[] = {
	{"TITLE", "Title"},
	{"ARTIST", "Artist"},
	{"GAME", "Album"},
	{"SYSTEM", "System"},
	{"DATE", "Date"},
	{"ENCODED_BY", "Encoded by"},
	{"COMMENT", "Comments"},
};

}

struct stream::state {
	std::vector<uint8_t> bytes; // what the loader reads from
	DATA_LOADER* loader = nullptr;
	PlayerA player;
	uint32_t rate = 0;
	bool repeat = false;
	bool has_loop = false;
	double duration = 0; // the song's first time through
	std::vector<INT32> buffer = std::vector<INT32>(block_frames * 2);
	std::vector<info_line> file_info;
	std::vector<info_line> tags;
	std::vector<info_line> info;

	~state() {
		player.Stop();
		player.UnloadFile();
		player.UnregisterAllPlayers();
		if (loader)
			DataLoader_Deinit(loader);
	}

	// Plays the song once, or through its loop for ever
	void set_loop_count(bool repeat_on) {
		PlayerA::Config config = player.GetConfiguration();
		config.loopCount = repeat_on ? 0 : 1;
		config.fadeSmpls = 0;
		config.endSilenceSmpls = 0;
		player.SetConfiguration(config);
	}
};

stream::stream(std::unique_ptr<state> s) : m_state(std::move(s)) {}
stream::stream(stream&&) noexcept = default;
stream& stream::operator=(stream&&) noexcept = default;
stream::~stream() = default;

std::optional<stream> stream::open(std::vector<uint8_t> bytes, const options& settings, std::string& error) {
	auto s = std::make_unique<state>();
	s->bytes = std::move(bytes);
	s->rate = uint32_t(output_rates[std::clamp(settings.rate, 0, int(std::size(output_rates)) - 1)]);
	PlayerA& player = s->player;

	// Every format the library plays. It picks the one the file is in.
	player.RegisterPlayerEngine(new VGMPlayer);
	player.RegisterPlayerEngine(new S98Player);
	player.RegisterPlayerEngine(new DROPlayer);
	player.RegisterPlayerEngine(new GYMPlayer);
	if (player.SetOutputSettings(s->rate, 2, 32, UINT32(block_frames))) {
		error = "the sample rate isn't supported";
		return std::nullopt;
	}

	s->loader = MemoryLoader_Init(s->bytes.data(), UINT32(s->bytes.size()));
	if (!s->loader) {
		error = "the file can't be read";
		return std::nullopt;
	}
	DataLoader_SetPreloadBytes(s->loader, 0x100);
	if (DataLoader_Load(s->loader) || player.LoadFile(s->loader)) {
		error = "the file isn't a song libvgm can play, or it is cut short";
		return std::nullopt;
	}

	stream result(std::move(s));
	state& st = *result.m_state;
	PlayerBase& engine = *st.player.GetPlayer();
	st.set_loop_count(false);
	st.player.Start();
	st.duration = st.player.GetTotalTime(PLAYTIME_LOOP_INCL);

	// What the file and the song say about themselves
	PLR_SONG_INFO song = {};
	engine.GetSongInfo(song);
	st.has_loop = song.loopTick != UINT32(-1);
	std::string format = engine.GetPlayerName();
	if (song.fileVerMaj || song.fileVerMin)
		format += std::format(" {:X}.{:02X}", song.fileVerMaj, song.fileVerMin);
	st.file_info.emplace_back("Format", format);

	for (const char* const* tag = engine.GetTags(); tag && *tag; tag += 2) {
		for (const auto& [key, name] : tag_names) {
			if (std::string_view(tag[0]) == key && *tag[1])
				st.tags.emplace_back(name, tag[1]);
		}
	}

	std::vector<PLR_DEV_INFO> devices;
	engine.GetSongDeviceInfo(devices);
	for (const PLR_DEV_INFO& device : devices) {
		if (device.parentIdx != UINT32(-1))
			continue; // a part of another device
		const char* name = SndEmu_GetDevName(device.type, 0, device.devCfg);
		st.info.emplace_back("Sound chip", std::format("{} at {:.6g} MHz", name ? name : "unknown", device.devCfg->clock / 1e6));
	}
	st.info.emplace_back("Loop", st.has_loop ? "Yes" : "No");
	return result;
}

uint32_t stream::sample_rate() const {
	return m_state->rate;
}

double stream::duration() const {
	return m_state->duration;
}

const std::vector<info_line>& stream::file_info() const {
	return m_state->file_info;
}

const std::vector<info_line>& stream::tags() const {
	return m_state->tags;
}

const std::vector<info_line>& stream::info() const {
	return m_state->info;
}

size_t stream::read(float* out, size_t frames, double& time) {
	state& s = *m_state;
	frames = std::min(frames, block_frames);
	size_t rendered = 0;

	// The song can end on the first frame of a block, and then a song that repeats starts over
	for (int attempt = 0; attempt < 2 && rendered == 0; attempt++) {
		if (s.player.GetState() & PLAYSTATE_FIN) {
			if (!s.repeat)
				return 0;
			s.player.Start();
		}
		time = s.player.GetCurTime((s.repeat ? PLAYTIME_LOOP_EXCL : PLAYTIME_LOOP_INCL) | PLAYTIME_TIME_FILE);
		rendered = s.player.Render(UINT32(frames * 2 * sizeof(INT32)), s.buffer.data()) / (2 * sizeof(INT32));
	}
	for (size_t i = 0; i < rendered * 2; i++)
		out[i] = float(double(s.buffer[i]) / 2147483648.0);
	return rendered;
}

void stream::seek(double seconds) {
	state& s = *m_state;
	seconds = std::clamp(seconds, 0.0, s.duration);
	s.player.Seek(PLAYPOS_SAMPLE, UINT32(seconds * s.rate));
}

void stream::set_repeat(bool repeat) {
	state& s = *m_state;
	s.repeat = repeat;
	s.set_loop_count(repeat);
}

}
