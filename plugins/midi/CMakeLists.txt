# MIDI: reading MIDI files and playing them through the Microsoft GS Wavetable Synth, for the plugin
# and its tests
add_library(tegu_midi STATIC
	msgs/control.cpp
	msgs/csynth.cpp
	msgs/dls.cpp
	msgs/instr.cpp
	msgs/midi.cpp
	msgs/mix.cpp
	msgs/msgs.cpp
	msgs/voice.cpp
	song.cpp
	sound_set.cpp
	stream.cpp)
tegu_target_defaults(tegu_midi)
target_include_directories(tegu_midi PUBLIC "${plugins_source_dir}")
target_link_libraries(tegu_midi PUBLIC tegu_plugin_util)

tegu_bundled_plugin(midi SOURCES midi_plugin.cpp LIBRARIES tegu_midi)

foreach(subject IN ITEMS midi_song midi_stream)
	tegu_plugin_part_test(${subject} tegu_midi)
endforeach()
tegu_plugin_test(midi)
