#include "milkdrop3/data_files.hpp"

// The arrays come from the sources tools/embed_file.cmake writes from engine/data, at global scope
#define MILKDROP3_DATA_ARRAY(name) \
	extern const uint8_t milkdrop3_##name[]; \
	extern const size_t milkdrop3_##name##_size;
#define MILKDROP3_DATA_FILE(name) \
	data_file name() { \
		return {milkdrop3_##name, milkdrop3_##name##_size}; \
	}
#define MILKDROP3_DATA_FILES(x) x(include_fx) x(warp_vs_fx) x(warp_ps_fx) x(comp_vs_fx) x(comp_ps_fx) x(blur_vs_fx) x(blur1_ps_fx) x(blur2_ps_fx)

MILKDROP3_DATA_FILES(MILKDROP3_DATA_ARRAY)

namespace milkdrop3 {

MILKDROP3_DATA_FILES(MILKDROP3_DATA_FILE)

}
