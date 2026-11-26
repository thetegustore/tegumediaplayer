# Turns the strings the player shows into a STRINGTABLE resource and a header that names their IDs.
#
# Each JSON file in the folder holds one subject's strings as an object of names and texts:
#   options_window.json:  {"title": "Options", "cant_save": "Can't save the settings: {0}"}
# The header declares each string as tegu::str::<file name>::<name>, and ui_string() and
# format_ui_string() in util/ui_string.hpp read them. A text marks the arguments of
# format_ui_string() with {0}, {1} and so on, and writes a brace as {{ or }}.
#
# Editing a file runs CMake again on the next build. The outputs are written only when they change,
# so a change to a text rebuilds only the resources.
#
# The IDs count up from first_id, so tables that share a program need ranges that don't overlap.

function(tegu_string_table strings_dir first_id rc_file header_file)
	file(GLOB files CONFIGURE_DEPENDS "${strings_dir}/*.json")
	list(SORT files)
	set(id ${first_id})
	set(rc "#include <winresrc.h>\n\n#pragma code_page(65001)\n\nLANGUAGE LANG_ENGLISH, SUBLANG_ENGLISH_US\n\nSTRINGTABLE\nBEGIN\n")
	set(header "#pragma once\n\n#include \"util/ui_string.hpp\"\n\nnamespace tegu::str {\n")
	foreach(file IN LISTS files)
		set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
		get_filename_component(subject "${file}" NAME_WE)
		if(NOT subject MATCHES "^[a-z][a-z0-9_]*$")
			message(FATAL_ERROR "${file}: the file name must be a lower_snake_case name")
		endif()
		file(READ "${file}" json)
		string(JSON type ERROR_VARIABLE error TYPE "${json}")
		if(error OR NOT type STREQUAL "OBJECT")
			message(FATAL_ERROR "${file}: the file must hold a JSON object of names and texts ${error}")
		endif()
		string(APPEND header "\nnamespace ${subject} {\n")
		string(JSON count LENGTH "${json}")
		if(count GREATER 0)
			math(EXPR last "${count} - 1")
			foreach(i RANGE ${last})
				string(JSON name MEMBER "${json}" ${i})
				string(JSON type TYPE "${json}" "${name}")
				if(NOT name MATCHES "^[a-z][a-z0-9_]*$")
					message(FATAL_ERROR "${file}: \"${name}\" must be a lower_snake_case name")
				endif()
				if(NOT type STREQUAL "STRING")
					message(FATAL_ERROR "${file}: the value of \"${name}\" must be a string")
				endif()
				string(JSON text GET "${json}" "${name}")

				# The resource compiler reads \ as an escape, and "" as a quote
				string(REPLACE "\\" "\\\\" text "${text}")
				string(REPLACE "\"" "\"\"" text "${text}")
				string(REPLACE "\n" "\\n" text "${text}")
				string(REPLACE "\t" "\\t" text "${text}")
				string(APPEND rc "\t${id}, \"${text}\"\n")
				string(APPEND header "inline constexpr string_id ${name}{${id}};\n")
				math(EXPR id "${id} + 1")
			endforeach()
		endif()
		string(APPEND header "}\n")
	endforeach()
	string(APPEND rc "END\n")
	string(APPEND header "\n}\n")

	foreach(output IN ITEMS rc header)
		set(path "${${output}_file}")
		file(WRITE "${path}.new" "${${output}}")
		file(COPY_FILE "${path}.new" "${path}" ONLY_IF_DIFFERENT)
		file(REMOVE "${path}.new")
	endforeach()
endfunction()
