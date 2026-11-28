#pragma once

// The binary interface between Tegu Media Player and plugin DLLs, besides the messages that
// tegu/message.h describes. Plugin authors use tegu/plugin.h, which builds on this.
//
// A plugin DLL exports one function, tegu_load, which the player calls once when it loads the DLL
// in the plugin's process. The player passes a hello message and gets the plugin's back, which lists
// the plugin's functions. The player calls them from one thread. Audio, video and pictures go
// through the functions and the structs below, and everything else through messages.

#include <cstddef>
#include <cstdint>

#define TEGU_LOAD_ENTRY_POINT "tegu_load"

// The section of the DLL that the player reads without running any code. It holds a plugin_info
// message, a role message for each thing the plugin does, and a settings_info message for a plugin
// with settings. Each message starts on a boundary of tegu_info_alignment bytes and is padded with
// zeros to a multiple of it, and whole words of zeros may come between the messages.
#define TEGU_INFO_SECTION ".tegu"
inline constexpr size_t tegu_info_alignment = 8;

// Results of the functions that read and seek
#define TEGU_RESULT_OK 0
#define TEGU_RESULT_END 1 // the stream has no more to read
#define TEGU_RESULT_ERROR 2

// How a plugin gives its video frames. Frames in memory come as planes of pixels. Frames on the GPU
// are drawn by the plugin into a texture the player gives it, on the device of the open message,
// and the alpha channel of the GPU formats is ignored.
typedef enum tegu_pixel_format {
	TEGU_PIXELS_BGRA = 1,      // in memory, one plane of 8-bit blue, green, red and alpha
	TEGU_PIXELS_I420 = 2,      // in memory, 8-bit Y, U and V planes, with U and V at half the width and height
	TEGU_PIXELS_GPU_BGRA = 3,  // on the GPU, a DXGI_FORMAT_B8G8R8A8_UNORM texture
	TEGU_PIXELS_GPU_RGB10 = 4, // on the GPU, a DXGI_FORMAT_R10G10B10A2_UNORM texture, such as for HDR video
} tegu_pixel_format;

// The kind of pixels in a video frame. A plugin that describes its frames with tegu_video_format
// instead of tegu_pixel_format picks one.
typedef enum tegu_video_layout {
	TEGU_LAYOUT_NONE = 0,        // the plugin names its format with tegu_pixel_format
	TEGU_LAYOUT_PLANAR = 1,      // a Y plane, then a U plane and a V plane
	TEGU_LAYOUT_SEMIPLANAR = 2,  // a Y plane, then one plane of interleaved U and V samples
	TEGU_LAYOUT_BGRA = 3,        // 8-bit blue, green, red and alpha
	TEGU_LAYOUT_X2BGR10 = 4,     // 10-bit red, green and blue from the low bits up, then 2 bits that are ignored, in 32 bits
} tegu_video_layout;

// The format of a plugin's video frames. A sample of 9 to 16 bits takes 2 bytes, little-endian, and
// a sample of 8 bits takes 1.
//
// In memory, the planes of a frame come as the layout says. For layouts of Y, U and V, bit_depth
// is the number of bits in each sample's value, and bit_shift is how far that value is shifted up
// within the sample, so P010's samples have bit_depth 10 and bit_shift 6. chroma_shift_x and
// chroma_shift_y are the base 2 logarithms of how much smaller than the luma plane the chroma
// planes are, such as 1 and 1 for 4:2:0. They are 0 for the other layouts.
//
// On the GPU, a frame is a texture of the format the player names. Only these combinations exist:
// BGRA (DXGI_FORMAT_B8G8R8A8_UNORM) and X2BGR10 (DXGI_FORMAT_R10G10B10A2_UNORM) as drawn by the
// plugin with the alpha channel ignored, and semi-planar 4:2:0 as DXGI_FORMAT_NV12 with 8 bits and
// as DXGI_FORMAT_P010 with 10 bits shifted by 6.
typedef struct tegu_video_format {
	uint32_t layout;         // tegu_video_layout
	uint32_t gpu;            // 1 for frames on the GPU
	uint32_t bit_depth;      // 8 to 16
	uint32_t bit_shift;
	uint32_t chroma_shift_x; // 0 to 2
	uint32_t chroma_shift_y;
} tegu_video_format;

// The speaker a channel of audio is for. The first 18 are the speaker bits of a WAVEFORMATEXTENSIBLE
// channel mask in bit order, so TEGU_SPEAKER_FRONT_LEFT is SPEAKER_FRONT_LEFT, bit 0. The numbers
// are those of FFmpeg's AVChannel.
//
// Downmix left and right carry stereo with surround matrix-encoded into it, such as Dolby Surround.
// Binaural left and right are already rendered for headphones. The player leaves a channel of
// unknown position silent.
typedef enum tegu_speaker {
	TEGU_SPEAKER_FRONT_LEFT = 0,
	TEGU_SPEAKER_FRONT_RIGHT = 1,
	TEGU_SPEAKER_FRONT_CENTER = 2,
	TEGU_SPEAKER_LOW_FREQUENCY = 3,
	TEGU_SPEAKER_BACK_LEFT = 4,
	TEGU_SPEAKER_BACK_RIGHT = 5,
	TEGU_SPEAKER_FRONT_LEFT_OF_CENTER = 6,
	TEGU_SPEAKER_FRONT_RIGHT_OF_CENTER = 7,
	TEGU_SPEAKER_BACK_CENTER = 8,
	TEGU_SPEAKER_SIDE_LEFT = 9,
	TEGU_SPEAKER_SIDE_RIGHT = 10,
	TEGU_SPEAKER_TOP_CENTER = 11,
	TEGU_SPEAKER_TOP_FRONT_LEFT = 12,
	TEGU_SPEAKER_TOP_FRONT_CENTER = 13,
	TEGU_SPEAKER_TOP_FRONT_RIGHT = 14,
	TEGU_SPEAKER_TOP_BACK_LEFT = 15,
	TEGU_SPEAKER_TOP_BACK_CENTER = 16,
	TEGU_SPEAKER_TOP_BACK_RIGHT = 17,
	TEGU_SPEAKER_DOWNMIX_LEFT = 29,
	TEGU_SPEAKER_DOWNMIX_RIGHT = 30,
	TEGU_SPEAKER_WIDE_LEFT = 31,
	TEGU_SPEAKER_WIDE_RIGHT = 32,
	TEGU_SPEAKER_SURROUND_DIRECT_LEFT = 33,
	TEGU_SPEAKER_SURROUND_DIRECT_RIGHT = 34,
	TEGU_SPEAKER_LOW_FREQUENCY_2 = 35,
	TEGU_SPEAKER_TOP_SIDE_LEFT = 36,
	TEGU_SPEAKER_TOP_SIDE_RIGHT = 37,
	TEGU_SPEAKER_BOTTOM_FRONT_CENTER = 38,
	TEGU_SPEAKER_BOTTOM_FRONT_LEFT = 39,
	TEGU_SPEAKER_BOTTOM_FRONT_RIGHT = 40,
	TEGU_SPEAKER_SIDE_SURROUND_LEFT = 41,
	TEGU_SPEAKER_SIDE_SURROUND_RIGHT = 42,
	TEGU_SPEAKER_TOP_SURROUND_LEFT = 43,
	TEGU_SPEAKER_TOP_SURROUND_RIGHT = 44,
	TEGU_SPEAKER_BINAURAL_LEFT = 61,
	TEGU_SPEAKER_BINAURAL_RIGHT = 62,
	TEGU_SPEAKER_UNKNOWN = 0x300,
} tegu_speaker;

// Channel ordering of an ambisonic stream
typedef enum tegu_ambisonic_order_scheme {
	TEGU_AMBISONIC_ORDER_NONE = 0,
	TEGU_AMBISONIC_ORDER_ACN = 1,  // Ambisonic Channel Numbering (AmbiX): n = l * (l + 1) + m
	TEGU_AMBISONIC_ORDER_FUMA = 2, // Furse-Malham, up to third order: W X Y Z, R S T U V, K L M N O P Q
} tegu_ambisonic_order_scheme;

// Spherical harmonic normalization of an ambisonic stream
typedef enum tegu_ambisonic_normalization {
	TEGU_AMBISONIC_NORM_NONE = 0,
	TEGU_AMBISONIC_NORM_SN3D = 1, // Schmidt semi-normalized (AmbiX)
	TEGU_AMBISONIC_NORM_N3D = 2,  // full 3D orthonormal
	TEGU_AMBISONIC_NORM_FUMA = 3, // Furse-Malham, up to third order
} tegu_ambisonic_normalization;

// Ambisonic audio description in place of a speaker list. order is 0 when the audio isn't ambisonic.
// A stream of order N has (N + 1)^2 ambisonic channels, optionally followed by a head-locked stereo
// pair (L, R) when extra_stereo is 1 (as in Opus channel mapping family 2).
typedef struct tegu_ambisonic {
	uint32_t order;         // 1, 2, 3, ..., or 0 when not ambisonic
	uint32_t ordering;      // tegu_ambisonic_order_scheme
	uint32_t normalization; // tegu_ambisonic_normalization
	uint32_t extra_stereo;  // 1 when a head-locked stereo pair follows the ambisonic channels
} tegu_ambisonic;

// Samples that play from the time on. The samples stay valid until the plugin's next call.
typedef struct tegu_audio_block {
	const float* samples; // interleaved
	uint32_t frames;      // samples for each channel
	double time;          // seconds from the start of the media
} tegu_audio_block;

// A frame that shows from the time on for the duration. The pixels stay valid until the plugin's
// next call.
typedef struct tegu_video_frame {
	const uint8_t* planes[3]; // for frames in memory
	uint32_t strides[3];      // bytes from one row to the next in each plane
	double time;              // seconds from the start of the media
	double duration;

	// For frames on the GPU, the ID3D11Texture2D the plugin draws the frame into, which the player
	// sets before read_video. It has the media's size and format, and is one of a few the player
	// takes turns with. Its size is rounded up to an even number for NV12 and P010. It binds as a
	// render target and a shader resource, except as NV12 and P010, which bind as a shader resource
	// only, so the plugin fills them by copying into them.
	void* texture;
} tegu_video_frame;

// A picture for a visualizer to draw, and the audio that plays as it shows
typedef struct tegu_visualizer_frame {
	// The ID3D11Texture2D to draw into with the immediate context of the visualizer's device, as
	// DXGI_FORMAT_B8G8R8A8_UNORM, which binds as a render target and a shader resource. Its alpha
	// channel is ignored. Its size follows the window that shows it, so it can change from one frame
	// to the next.
	void* texture;
	uint32_t width;
	uint32_t height;

	// Seconds since the visualizer opened, without the time playback was paused
	double time;

	// The latest audio, as frames pairs of 32-bit float samples for the left and the right speaker,
	// interleaved. The last pair plays as the frame shows. Silence fills the time before playback
	// started and while nothing plays. The samples stay valid until render returns.
	const float* samples;
	uint32_t frames;
	int sample_rate;
} tegu_visualizer_frame;

extern "C" {

// Exported by the plugin as tegu_load. Takes the player's hello message and returns the plugin's,
// which stays valid while the DLL is loaded, with its size in reply_size.
typedef const uint8_t* (*tegu_load_function)(const uint8_t* hello, uint32_t size, uint32_t* reply_size);

// The player's, from its hello message. The plugin passes the host it got with open, and a message.
// It may post only while the player is in a call into the plugin, on that call's thread.
typedef void (*tegu_post_function)(void* host, const uint8_t* message, uint32_t size);

// Opens a file or a visualizer from the open or visualize message, and posts what the player should
// know through the host. Returns the plugin's state for it, or null after posting an error message.
typedef void* (*tegu_open_function)(void* host, const uint8_t* request, uint32_t size);
typedef void (*tegu_close_function)(void* state);

// The next audio block or video frame. Returns TEGU_RESULT_OK with it filled in, TEGU_RESULT_END at
// the end of the stream, or TEGU_RESULT_ERROR. A frame on the GPU is drawn into its texture with the
// immediate context of the device before read_video returns.
typedef int (*tegu_read_audio_function)(void* file, tegu_audio_block* block);
typedef int (*tegu_read_video_function)(void* file, tegu_video_frame* frame);

// Moves both streams to the time, in seconds from the start of the media, or to a moment before it.
// The player skips what comes before the time. Returns TEGU_RESULT_OK or TEGU_RESULT_ERROR.
typedef int (*tegu_seek_function)(void* file, double seconds);

// Draws the frame into its texture before it returns. Returns TEGU_RESULT_OK, or TEGU_RESULT_ERROR
// when the visualizer can't draw any more, which closes it.
typedef int (*tegu_render_function)(void* visualizer, const tegu_visualizer_frame* frame);

// Encodes the interleaved samples of an export the encoder's open function opened. With no frames,
// the audio has ended, and the encoder writes what it holds and finishes the file. Returns
// TEGU_RESULT_OK, or TEGU_RESULT_ERROR after posting an error message.
typedef int (*tegu_encode_function)(void* encoder, const float* samples, uint32_t frames);

// A message from the player to an open file or visualizer, or with a null state to the plugin as a
// whole
typedef void (*tegu_message_function)(void* state, const uint8_t* message, uint32_t size);

}
