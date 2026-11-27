#pragma once

#include "video/video_format.hpp"

#include <tegu/abi.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <windows.h>
#include <dxgiformat.h>

namespace tegu {

// Messages between the player and a plugin process, over a pair of anonymous pipes. The plugin
// process is the player's own executable, started with this command line:
//   <executable> --plugin-host <pipe to read> <pipe to write> <plugin DLL path>
//
// Audio blocks and video frames go through a shared_ring each, which the plugin process makes for
// each file it opens. Each slot carries the serial of its stream from the last seek, so the player
// can tell slots from before a seek. Frames on the GPU stay in shared_textures the plugin process
// makes for the file, and their slots say which texture holds the frame.
inline constexpr wchar_t plugin_host_argument[] = L"--plugin-host";

enum class plugin_command : uint32_t {
	open,               // open_payload, then the UTF-8 path
	seek,               // seek_payload
	select_audio_track, // track_payload
	set_repeat,         // an int32_t, 1 for on
	set_settings,       // the value of each of the plugin's settings in order, packed with pack_strings()
	close,
	quit,
	visualize,          // visualize_payload, then the UTF-8 name of the player's audio_tap
	resize_visualizer,  // visual_size
	close_visualizer,
	encode,             // encode_payload, then the encode message, as tegu/message.h encodes it
	close_encoder,      // stops an export that hasn't ended, such as when the user cancels it
};

enum class plugin_reply : uint32_t {
	heartbeat,   // about once a second, while the plugin isn't busy in a call
	opened,      // opened_payload, after the messages the plugin posted while it opened the file
	failed,      // the payload is the UTF-8 reason
	visualizing, // visualizing_payload
	message,     // a uint32_t plugin_target, then a message the plugin posted, as tegu/message.h encodes it
	encoding,    // the encoder opened, and reads the ring
	encoded,     // the encoder finished the file
};

// What a message the plugin posted is about
enum class plugin_target : uint32_t {
	file,
	visualizer,
	encoder,
};

// An export's samples go to the plugin process through a shared_ring of encode_slots, which the
// player makes for each export, named for the plugin process with the export's number. A slot holds
// frames * channels float samples after its header.
struct encode_payload {
	uint32_t ring_number;
	uint32_t slots;
	uint32_t slot_size;
	uint32_t padding;
};

struct encode_slot {
	uint32_t frames;
	uint32_t end; // 1 when the audio has ended, with no samples
	uint32_t padding[2];
};

// The frames an export slot holds at most
inline constexpr uint32_t encode_slot_frames = 4096;

struct message_header {
	uint32_t type;
	uint32_t size; // of the payload that follows
};

struct open_payload {
	LUID adapter;          // of the device the player shows video with
	uint32_t has_adapter;  // 0 when the player has no device
	int32_t sub_track;     // the open message's
	int32_t repeat;        // 1 when repeat is on, which the plugin hears before it reads anything
};

struct seek_payload {
	double seconds;
	int32_t audio_serial; // for the slots after the seek
	int32_t video_serial;
	int32_t fast;         // 1 for a fast seek, which only a plugin that handles msg::seek_mode is told
};

struct track_payload {
	int32_t index;
	int32_t audio_serial;
};

// What the player needs to read the file's streams. What the file holds came before it, in the
// plugin's media message.
struct opened_payload {
	uint32_t plays_repeat;         // 1 when the plugin repeats by itself, without a gap
	uint32_t selects_audio_tracks; // 1 when the plugin switches between its audio tracks
	uint32_t file_number;          // names the rings, together with the plugin process's ID
	uint32_t audio_slots;
	uint32_t audio_slot_size;
	uint32_t video_slots;
	uint32_t video_slot_size;
	uint32_t video_textures; // for frames on the GPU, 0 for frames in memory
	uint32_t handles_seek_mode; // 1 when the plugin lands a fast seek and an exact seek differently
};

// The size of the pictures a visualizer draws, in pixels
struct visual_size {
	uint32_t width;
	uint32_t height;
};

struct visualize_payload {
	LUID adapter; // of the device the player shows video with
	visual_size size;
};

// A visualizer draws its pictures into a shared_ring of visual_slots, which the plugin process makes
// when the visualizer opens, and into shared_textures it makes for each size. The ring and the
// textures are named for the plugin process with a number, as a file's are.
struct visualizing_payload {
	uint32_t ring_number;
	uint32_t slots;
	uint32_t textures; // for each size
};

struct visual_slot {
	uint32_t texture_number; // names the textures of the picture's size
	uint32_t texture;        // the index of the texture that holds the picture, from 0 to slots - 1
	visual_size size;
	uint32_t end; // 1 when the visualizer stopped, after an error, with no picture
	uint32_t padding[3];
};

// The largest message of a plugin the plugin process passes on, well below the largest message of
// the pipe
inline constexpr uint32_t max_plugin_message_size = 8 * 1024 * 1024;

// The plugin process keeps a slot's time rising when the plugin's times go back at a loop, so the
// player's clocks move on. The first slot after such a loop says where the loop starts and ends, in
// the plugin's own times, which are positions in the media.
struct loop_marker {
	uint32_t looped; // 1 for the first slot after a loop
	uint32_t padding;
	double start;
	double end;
};

// A slot of the audio ring holds this, then frames * channels float samples
struct audio_slot {
	int32_t serial;
	uint32_t end; // 1 when the stream has ended, with no samples
	uint32_t frames;
	uint32_t channels;
	uint32_t sample_rate;
	uint32_t padding1;
	double time;
	loop_marker loop;
	double padding2;
};

// What the plugin's frame_info messages say, as the frame of a slot carries it. Each slot holds the
// values in force for its frame, so a slot dropped after a seek loses nothing.
struct frame_info_slot {
	int32_t chroma_location; // as message.h says, 0 for unspecified
	uint32_t has_mastering;
	uint32_t has_content_light;
	uint32_t max_cll;
	uint32_t max_fall;
	uint32_t padding;
	double mastering[10]; // red, green, blue and white as x and y, then the minimum and maximum luminance
};

// A slot of the video ring holds this, then for frames in memory the planes as video_layout() places
// them
struct video_slot {
	int32_t serial;
	uint32_t end;     // 1 when the stream has ended, with no pixels
	uint32_t texture; // for frames on the GPU, the index of the texture that holds the frame
	uint32_t padding;
	double time;
	double duration;
	loop_marker loop;
	frame_info_slot info;
};

// The samples and pixels after a slot's header stay on a 16-byte boundary
static_assert(sizeof(audio_slot) % 16 == 0 && sizeof(video_slot) % 16 == 0);

// Where each plane of a video frame goes in a slot, after the video_slot header
struct video_layout {
	uint32_t offsets[3] = {};
	uint32_t strides[3] = {};
	uint32_t rows[3] = {};
	uint32_t plane_count = 0;
	uint32_t size = 0; // of the planes together
};
video_layout layout_video(int width, int height, const video_format& format);

// How long either side waits for a shared texture, which the other side holds only while it draws a
// frame into it
inline constexpr DWORD texture_wait_ms = 1000;

// The slots of a file's video ring, and the textures for frames on the GPU. A texture goes with its
// frame until the player is done with it: the plugin may have a frame in each slot, and the player
// holds the frames that wait in its queue, one in the thread that fills the queue, one held back
// during an exact seek and the one the renderer shows.
inline constexpr uint32_t video_ring_slots = 4;
inline constexpr uint32_t player_held_frames = 6;
inline constexpr uint32_t video_textures = video_ring_slots + player_held_frames;

// The texture format of a format on the GPU, or DXGI_FORMAT_UNKNOWN for one in memory
DXGI_FORMAT gpu_texture_format(const video_format& format);

// The name of a ring or a shared texture, unique to the plugin process and the file it opened
std::wstring shared_name(DWORD process_id, uint32_t file_number, const std::wstring& object);

// Strings in a payload, each as its uint32_t size and then its bytes
std::vector<uint8_t> pack_strings(const std::vector<std::string>& strings);

// The strings of a payload pack_strings() made, or nothing when the payload isn't one
std::optional<std::vector<std::string>> unpack_strings(std::span<const uint8_t> payload);

// Writes a whole message. Returns false once the pipe is broken.
bool write_message(HANDLE pipe, uint32_t type, const void* payload, uint32_t size);

// Waits for a whole message. Returns false once the pipe is broken or the message is too large to be
// one of the protocol's.
bool read_message(HANDLE pipe, uint32_t& type, std::vector<uint8_t>& payload);

}
