#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace tegu::organya {

inline constexpr size_t wave_count = 100;
inline constexpr size_t wave_size = 256;
inline constexpr size_t drum_count = 42;

// The instruments songs play: the waves of the melody channels and the drum samples, as in a .wdb
// file
struct soundbank {
	std::array<int8_t, wave_count * wave_size> waves = {}; // one period of each wave, signed
	std::array<std::vector<uint8_t>, drum_count> drums;     // unsigned, and empty for a drum the bank lacks
};

// Reads a soundbank from the bytes of a .wdb file: the waves, then for each drum its size as 4
// bytes and its samples. Returns nothing when the bytes are cut short.
std::optional<soundbank> read_soundbank(std::span<const uint8_t> bytes);

// Reads a .wdb file. Returns nothing when it can't be read or isn't a soundbank.
std::optional<soundbank> load_soundbank(const std::filesystem::path& path);

// The default soundbank, which the plugin holds
const soundbank& builtin_soundbank();

}
