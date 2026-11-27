#pragma once

#include "audio/audio_output.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tegu {

// The start and the end of a file's audio, decoded on their own by the FFmpeg plugin in a process
// that runs this program, to compare with what the player played across a loop. Samples are
// interleaved.
struct reference_audio {
	audio_output::format format; // of the stream the player picks, without resampling
	std::vector<float> head;     // the first seconds
	std::vector<float> tail;     // the last seconds
	int64_t tail_start = 0;      // frame of the stream where the tail starts
	int64_t frames = 0;          // in the whole stream
};

// Decodes the audio stream the player would pick, keeping head_seconds from its start and
// tail_seconds from its end. Returns a format with no channels when the file has no audio.
reference_audio decode_reference_audio(const std::wstring& path, double head_seconds, double tail_seconds);

}
