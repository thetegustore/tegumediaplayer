#pragma once

#include "export/pcm_source.hpp"
#include "ffmpeg/ffmpeg.hpp"

#include <cmath>
#include <filesystem>
#include <memory>
#include <vector>

namespace tegu {

// The audio of a file FFmpeg reads, decoded as fast as the export reads it
class ffmpeg_pcm_source final : public pcm_source {
public:
	~ffmpeg_pcm_source() override;

	// Opens the file's audio stream with the index in the file, or its best audio stream for -1.
	// Returns null for a file it can't read, with the reason in the error.
	static std::unique_ptr<ffmpeg_pcm_source> open(const std::filesystem::path& path, int stream_index, std::string& error);

	format pcm_format() const override { return m_format; }
	double duration() const override { return m_duration; }
	const export_metadata& metadata() const override { return m_metadata; }
	bool read(float* out, size_t frames, size_t& read) override;
	std::string error() const override { return m_error; }

private:
	ffmpeg_pcm_source() = default;

	bool start(const std::filesystem::path& path, int stream_index);

	// Decodes the next frame into m_pending. Returns false at the end of the stream or after an error,
	// which sets m_error.
	bool decode_more();

	// Converts the frame, or what the converter still holds for none, into m_pending
	bool convert(const AVFrame* frame);
	bool configure_converter(const AVFrame& frame);
	void read_metadata();

	av::format_context_ptr m_file;
	av::codec_context_ptr m_codec;
	av::swr_ptr m_swr;
	av::frame_ptr m_frame;
	av::packet_ptr m_packet;
	int m_stream = -1;

	// What the converter takes in, which changes when the stream's does
	int m_in_rate = 0;
	AVChannelLayout m_in_layout = {};
	int m_in_sample_format = AV_SAMPLE_FMT_NONE;
	AVChannelLayout m_out_layout = {};

	format m_format;
	double m_duration = NAN;
	export_metadata m_metadata;
	std::string m_error;

	std::vector<float> m_pending; // converted samples not yet read
	size_t m_pending_start = 0;   // in samples
	bool m_flushed = false;       // the decoder was told the stream ended
	bool m_drained = false;       // the converter gave back what it held
};

}
