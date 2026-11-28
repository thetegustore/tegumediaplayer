#pragma once

// AC-3 files with dynamic range compression, which FFmpeg's encoder doesn't write. A tone is encoded
// by FFmpeg, and the first audio block of each frame gets the dynamic range word, by the bit stream
// syntax of ATSC A/52.

#include "ffmpeg/ffmpeg.hpp"

extern "C" {
#include <libavutil/crc.h>
}

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

namespace tegu::test {

namespace ac3_detail {

inline std::vector<uint8_t> to_bits(std::span<const uint8_t> bytes) {
	std::vector<uint8_t> bits;
	for (uint8_t byte : bytes) {
		for (int shift = 7; shift >= 0; shift--)
			bits.push_back(uint8_t((byte >> shift) & 1));
	}
	return bits;
}

inline std::vector<uint8_t> to_bytes(const std::vector<uint8_t>& bits) {
	std::vector<uint8_t> bytes(bits.size() / 8, 0);
	for (size_t i = 0; i < bits.size(); i++)
		bytes[i / 8] |= uint8_t(bits[i] << (7 - i % 8));
	return bytes;
}

// The 16-bit word at the offset that makes the CRC of the bytes from begin to end zero, as A/52 has
// crc1 and crc2 do. The CRC is linear in the word, so each bit of the word adds a column to it.
inline std::optional<uint16_t> solve_crc(std::vector<uint8_t> frame, size_t begin, size_t end, size_t at) {
	const AVCRC* table = av_crc_get_table(AV_CRC_16_ANSI);
	auto remainder = [&](uint32_t word) {
		frame[at] = uint8_t(word >> 8);
		frame[at + 1] = uint8_t(word);
		return av_crc(table, 0, frame.data() + begin, end - begin);
	};
	uint32_t base = remainder(0);
	uint32_t columns[16];
	for (int k = 0; k < 16; k++)
		columns[k] = remainder(1u << k) ^ base;
	for (uint32_t word = 0; word < 0x10000; word++) {
		uint32_t r = base;
		for (int k = 0; k < 16; k++) {
			if ((word >> k) & 1)
				r ^= columns[k];
		}
		if (r == 0)
			return uint16_t(word);
	}
	return std::nullopt;
}

// The bytes from the start of the frame that crc1 covers: five eighths of the frame, in 16-bit words
inline size_t five_eighths(size_t frame_size) {
	return ((frame_size >> 2) + (frame_size >> 4)) << 1;
}

// Both CRCs of the frame, worked out again
inline bool seal(std::vector<uint8_t>& frame) {
	size_t size = frame.size();
	size_t part = five_eighths(size);
	std::optional<uint16_t> crc1 = solve_crc(frame, 2, part, 2);
	if (!crc1)
		return false;
	frame[2] = uint8_t(*crc1 >> 8);
	frame[3] = uint8_t(*crc1);
	std::optional<uint16_t> crc2 = solve_crc(frame, part, size, size - 2);
	if (!crc2)
		return false;
	frame[size - 2] = uint8_t(*crc2 >> 8);
	frame[size - 1] = uint8_t(*crc2);
	return true;
}

// Sets the dynamic range word of the frame's first audio block, for a mono frame of FFmpeg's. The
// eight bits come out of the zeros that pad the frame before its last fields: auxdatae, crcrsv and
// crc2. Returns false for a frame that isn't one this reads, or that lacks the padding.
inline bool add_dynamic_range(std::vector<uint8_t>& frame, uint8_t dynrng) {
	std::vector<uint8_t> bits = to_bits(frame);
	size_t at = 40; // after syncword, crc1, fscod and frmsizecod
	auto read = [&](int count) {
		uint32_t value = 0;
		for (int i = 0; i < count && at < bits.size(); i++)
			value = (value << 1) | bits[at++];
		return value;
	};

	// Bit stream information for one full-bandwidth channel, acmod 1
	uint32_t bsid = read(5);
	read(3); // bsmod
	if (bsid > 8 || read(3) != 1)
		return false;
	read(1); // lfeon
	read(5); // dialnorm
	if (read(1))
		read(8); // compr
	if (read(1))
		read(8); // langcod
	if (read(1))
		read(7); // mixlevel and roomtyp
	read(2); // copyrightb and origbs
	for (int i = 0; i < 2; i++) {
		if (read(1))
			read(14); // timecod1 and timecod2, or xbsi1 and xbsi2
	}
	if (read(1)) {
		uint32_t addbsil = read(6);
		at += (addbsil + 1) * 8;
	}

	// The first audio block: blksw and dithflag for the channel, then dynrnge
	read(2);
	size_t dynrnge = at;
	if (dynrnge >= bits.size() || bits[dynrnge] != 0)
		return false;

	// The padding has to be zeros well beyond the eight bits taken from it
	constexpr size_t last_fields = 18;
	constexpr size_t padding_checked = 256;
	size_t tail = bits.size() - last_fields;
	for (size_t i = tail - padding_checked; i < tail; i++) {
		if (bits[i])
			return false;
	}

	std::vector<uint8_t> out(bits.begin(), bits.begin() + std::ptrdiff_t(dynrnge));
	out.push_back(1);
	for (int shift = 7; shift >= 0; shift--)
		out.push_back(uint8_t((dynrng >> shift) & 1));
	out.insert(out.end(), bits.begin() + std::ptrdiff_t(dynrnge + 1), bits.begin() + std::ptrdiff_t(tail - 8));
	out.insert(out.end(), bits.begin() + std::ptrdiff_t(tail), bits.end());
	frame = to_bytes(out);
	return seal(frame);
}

}

// Writes a raw AC-3 file of a mono 1 kHz tone at a quarter of full scale, 48 kHz, whose frames carry
// the dynamic range word. In FFmpeg's decoder, word 0xE0 scales the audio by one half.
inline bool write_ac3_with_dynamic_range(const std::filesystem::path& path, uint8_t dynrng, int frame_count) {
	const AVCodec* encoder = avcodec_find_encoder(AV_CODEC_ID_AC3);
	if (!encoder)
		return false;
	av::codec_context_ptr codec(avcodec_alloc_context3(encoder));
	codec->sample_rate = 48000;
	codec->sample_fmt = AV_SAMPLE_FMT_FLTP;
	codec->bit_rate = 640000;
	av_channel_layout_default(&codec->ch_layout, 1);
	if (avcodec_open2(codec.get(), encoder, nullptr) < 0)
		return false;

	av::frame_ptr frame(av_frame_alloc());
	frame->nb_samples = codec->frame_size;
	frame->format = codec->sample_fmt;
	frame->sample_rate = codec->sample_rate;
	av_channel_layout_copy(&frame->ch_layout, &codec->ch_layout);
	if (av_frame_get_buffer(frame.get(), 0) < 0)
		return false;

	FILE* file = nullptr;
	if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file)
		return false;
	av::packet_ptr packet(av_packet_alloc());
	bool ok = true;
	auto drain = [&] {
		while (ok && avcodec_receive_packet(codec.get(), packet.get()) == 0) {
			// Working out the encoder's own CRCs again has to give its frame back
			std::vector<uint8_t> bytes(packet->data, packet->data + packet->size);
			std::vector<uint8_t> resealed = bytes;
			ok = ac3_detail::seal(resealed) && resealed == bytes;
			ok = ok && ac3_detail::add_dynamic_range(bytes, dynrng) && std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
			av_packet_unref(packet.get());
		}
	};
	int64_t sample = 0;
	for (int f = 0; f < frame_count && ok; f++) {
		if (av_frame_make_writable(frame.get()) < 0)
			ok = false;
		auto* samples = reinterpret_cast<float*>(frame->data[0]);
		for (int i = 0; i < frame->nb_samples; i++, sample++)
			samples[i] = float(0.25 * std::sin(2 * std::numbers::pi * 1000 * double(sample) / 48000));
		frame->pts = sample - frame->nb_samples;
		ok = ok && avcodec_send_frame(codec.get(), frame.get()) == 0;
		drain();
	}
	ok = ok && avcodec_send_frame(codec.get(), nullptr) == 0;
	drain();
	return std::fclose(file) == 0 && ok;
}

}
