#pragma once

namespace tegu {

// What the user can ask of the main window, from a key, the menu bar or the control bar
enum class command {
	open,
	add_to_playlist,
	save_playlist,
	export_audio,
	exit,
	toggle_pause,
	next_item,
	previous_item,
	seek_back,
	seek_forward,
	seek_back_long,
	seek_forward_long,
	go_to_start,
	step_frame,
	step_back_frame,
	volume_up,
	volume_down,
	volume_up_fine,
	volume_down_fine,
	toggle_mute,
	speed_up,
	speed_down,
	cycle_repeat, // off, then the playlist, then the file
	repeat_off,
	repeat_playlist,
	repeat_file,
	toggle_shuffle,
	next_sub_track,
	previous_sub_track,
	next_audio_track,
	toggle_fullscreen,
	leave_fullscreen,
	toggle_playlist,
	media_info,
	codec_info,
	options,
	check_for_updates,
	about,
};

}
