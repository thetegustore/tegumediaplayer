#include "midi/stream.hpp"

#include <algorithm>
#include <cassert>

namespace tegu::midi {

namespace {

constexpr int64_t prime_frames = MsgsDevice::PrimeFrames;

// The audio engine of Windows renders the synth in passes of 10 ms
constexpr uint64_t passes_per_second = 100;

// Notes may go on sounding this long after the song's end, so a note that never fades can't keep the
// song from ending
constexpr int64_t tail_frames = 10 * int64_t(sample_rate);

}

stream::stream(std::shared_ptr<const song> song, std::shared_ptr<const CDLSCollection> sound_set, const options& options)
	: m_song(std::move(song)), m_sound_set(std::move(sound_set)), m_compatibility(synth_compatibility(options)), m_exact_timing(options.exact_timing) {
	const std::vector<event>& events = m_song->events;
	m_event_frames.reserve(events.size());
	for (const event& e : events)
		m_event_frames.push_back(m_song->frame(e.time, sample_rate));
	m_end_frame = m_song->frame(m_song->end, sample_rate);

	// A loop has to last a frame at least, or else the whole song repeats
	uint64_t loop_start = m_song->loop_start;
	m_loop_end_time = m_song->loop_end;
	m_loop_start_frame = m_song->frame(loop_start, sample_rate);
	m_loop_end_frame = m_song->frame(m_loop_end_time, sample_rate);
	if (m_loop_end_frame <= m_loop_start_frame) {
		loop_start = 0;
		m_loop_end_time = m_song->end;
		m_loop_start_frame = 0;
		m_loop_end_frame = m_end_frame;
	}
	auto before = [](const event& e, uint64_t time) { return e.time < time; };
	auto after = [](uint64_t time, const event& e) { return time < e.time; };
	m_loop_first = size_t(std::lower_bound(events.begin(), events.end(), loop_start, before) - events.begin());
	m_loop_last = size_t(std::upper_bound(events.begin(), events.end(), m_loop_end_time, after) - events.begin());

	restart();
	while (render_pass()) {
	}
	m_length = uint64_t(std::max<int64_t>(m_pass_start + int64_t(m_samples.size() / 2), 0));
	restart();
}

size_t stream::read(float* out, size_t frames, uint64_t& start) {
	size_t done = 0;
	while (done < frames) {
		size_t in_pass = m_samples.size() / 2;
		if (m_pass_read == in_pass) {
			if (!render_pass())
				break;
			continue;
		}

		// The frames before the song starts are left out
		int64_t at = m_pass_start + int64_t(m_pass_read);
		if (at < 0) {
			m_pass_read = size_t(std::min<int64_t>(int64_t(in_pass), -m_pass_start));
			continue;
		}

		// A block ends where the loop starts over
		if (!m_jumps.empty() && m_jumps.front().frame <= uint64_t(at)) {
			if (done > 0)
				break;
			m_read_offset = m_jumps.front().offset;
			m_jumps.pop_front();
			continue;
		}

		if (done == 0)
			start = uint64_t(at) - m_read_offset;
		size_t count = std::min(frames - done, in_pass - m_pass_read);
		if (!m_jumps.empty())
			count = size_t(std::min<uint64_t>(count, m_jumps.front().frame - uint64_t(at)));
		const int16_t* in = m_samples.data() + m_pass_read * 2;
		for (size_t i = 0; i < count * 2; i++)
			out[done * 2 + i] = float(in[i]) / 32768.0f;
		m_pass_read += count;
		done += count;
	}
	return done;
}

// Plays the song again from the start without keeping what it renders up to the frame
void stream::seek(uint64_t frame) {
	restart();
	while (m_pass_start + int64_t(m_samples.size() / 2) <= int64_t(frame) && render_pass()) {
	}
	m_pass_read = size_t(std::clamp<int64_t>(int64_t(frame) - m_pass_start, 0, int64_t(m_samples.size() / 2)));
}

void stream::set_repeat(bool repeat) {
	m_repeat = repeat;
}

// A new device, as the synth's MIDI device is when it opens
void stream::restart() {
	m_device = std::make_unique<MsgsDevice>();
	int32_t result = m_device->Open(*m_sound_set, m_compatibility);
	assert(result >= 0);
	(void)result;
	m_next = 0;
	m_pass = 0;
	m_offset = 0;
	m_last_stamp = 0;
	m_jumps.clear();
	m_read_offset = 0;
	m_samples.clear();
	m_pass_start = -prime_frames;
	m_pass_read = 0;
}

// The messages a sequencer would have sent since the pass before. The device's driver stamps them
// all with the time of the pass that follows, which snaps them to the passes of the audio engine.
void stream::send_due_messages() {
	const std::vector<event>& events = m_song->events;
	const uint64_t rendered = m_device->Rendered();
	for (;;) {
		size_t last = m_repeat ? m_loop_last : events.size();
		while (m_next < last && m_event_frames[m_next] + m_offset <= rendered) {
			const event& e = events[m_next];
			uint64_t frame = m_event_frames[m_next] + m_offset;
			m_next++;

			// Of the messages at the loop end, a loop plays only those that end notes
			if (m_repeat && e.time == m_loop_end_time && !e.is_note_off())
				continue;
			STIME stamp = m_exact_timing ? MsgsDevice::StampFor(frame) : m_device->TimeNow();
			if (e.sysex_size)
				m_device->LongMsg(m_song->sysex.data() + e.sysex_offset, e.sysex_size, stamp);
			else
				m_device->ShortMsg(e.message, stamp);
			m_last_stamp = stamp;
		}
		if (!m_repeat || m_next < last || rendered < m_loop_end_frame + m_offset)
			return;

		// The loop starts over where it ends, or at once when repeat came on after the loop end
		uint64_t jump = std::max(m_loop_end_frame + m_offset, rendered);
		m_offset = jump - m_loop_start_frame;
		m_jumps.push_back({jump, m_offset});
		m_next = m_loop_first;
	}
}

bool stream::at_end() const {
	if (m_repeat || m_next < m_song->events.size())
		return false;
	int64_t frame = int64_t(m_device->Rendered()) - prime_frames;
	int64_t end = int64_t(m_end_frame + m_offset);
	if (frame < end || m_last_stamp >= m_device->Position())
		return false;
	return m_device->IsIdle() || frame > end + tail_frames;
}

// The next pass of the audio engine, which drains the frames the engine plays in one pass
bool stream::render_pass() {
	send_due_messages();
	if (at_end())
		return false;
	// A pass that isn't a whole number of frames long ends at the frame it reaches
	uint64_t first = m_pass * sample_rate / passes_per_second;
	uint64_t next = (m_pass + 1) * sample_rate / passes_per_second;
	m_pass++;
	m_pass_start = int64_t(m_device->Rendered()) - prime_frames;
	m_samples.resize(size_t(next - first) * 2);
	m_device->Render(m_samples.data(), uint32_t(next - first));
	m_pass_read = 0;
	return true;
}

}
