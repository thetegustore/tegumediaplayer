#pragma once

namespace tegu {

// How a frame grows when the window shows it larger than its own size
enum class upscale_filter {
	catmull_rom, // sharp, with slight halos at hard edges
	bilinear,    // soft
	nearest,     // each pixel as a block
};

// Nits of SDR white, as BT.2408 places it in HDR
inline constexpr int default_sdr_white_nits = 203;

// The user's choices for how video shows
struct video_options {
	upscale_filter upscale = upscale_filter::catmull_rom;
	int sdr_white = default_sdr_white_nits; // HDR video tone mapped to SDR shows this many nits as white
	bool hdr = true; // HDR video shows in HDR on a monitor with HDR turned on, else always in SDR
	int hdr_brightness = 100; // percent of its own brightness that HDR video shows with in HDR

	bool operator==(const video_options&) const = default;
};

}
