#pragma once

#include <cstddef>
#include <cstdint>

// The shader files of MilkDrop's data folder, built into the plugin
namespace milkdrop3 {

struct data_file {
	const uint8_t* bytes;
	size_t size;
};

data_file include_fx();
data_file warp_vs_fx();
data_file warp_ps_fx();
data_file comp_vs_fx();
data_file comp_ps_fx();
data_file blur_vs_fx();
data_file blur1_ps_fx();
data_file blur2_ps_fx();

}
