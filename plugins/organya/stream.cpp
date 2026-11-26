#include "organya/stream.hpp"

#include <algorithm>

namespace tegu::organya {

namespace {

// How far apart the snapshots are, so a seek renders less than this from the snapshot before it
constexpr uint64_t snapshot_frames = dsound::output_rate * 2;

constexpr size_t scratch_frames = 4096;

}

stream::stream(std::shared_ptr<const song> song, const soundbank& bank, const options& options) : m_player(std::move(song), bank, options) {
	m_snapshots.push_back(m_player);
	m_scratch.resize(scratch_frames * 2);
}

size_t stream::read(float* out, size_t frames, uint64_t& start) {
	keep_snapshot();
	start = m_player.frame();
	return m_player.render(out, frames);
}

// Goes on from the last snapshot at or before the frame and renders from there to the frame
void stream::seek(uint64_t frame) {
	frame = std::min(frame, length());
	auto after = std::upper_bound(m_snapshots.begin(), m_snapshots.end(), frame, [](uint64_t f, const player& p) { return f < p.frame(); });
	m_player = *std::prev(after);
	m_player.set_repeat(m_repeat);

	uint64_t left = frame - m_player.frame();
	while (left > 0) {
		keep_snapshot();
		size_t rendered = m_player.render(m_scratch.data(), size_t(std::min<uint64_t>(scratch_frames, left)));
		if (rendered == 0)
			break;
		left -= rendered;
	}
}

void stream::set_repeat(bool repeat) {
	m_repeat = repeat;
	m_player.set_repeat(repeat);
}

void stream::keep_snapshot() {
	if (!m_player.repeated() && m_player.frame() >= m_snapshots.back().frame() + snapshot_frames)
		m_snapshots.push_back(m_player);
}

}
