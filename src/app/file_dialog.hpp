#pragma once

#include <optional>
#include <string>
#include <vector>

#include <windows.h>

namespace tegu {

// Asks the user for a file to play. Returns nothing when the dialog is cancelled.
std::optional<std::wstring> pick_media_file(HWND owner);

// Asks the user for files to play. Returns none when the dialog is cancelled.
std::vector<std::wstring> pick_media_files(HWND owner);

// A kind of file the save dialog offers
struct save_type {
	std::wstring name;      // such as L"XSPF playlist"
	std::wstring extension; // without the dot
};

// Asks the user where to save a file of one of the types, the first chosen at the start. The path
// ends in the extension of the type the user chose, unless the user typed another of the types'
// extensions. Returns nothing when the dialog is cancelled.
std::optional<std::wstring> pick_save_file(HWND owner, const std::vector<save_type>& types);

// Asks the user for a file, listing those that match the patterns, such as "*.wdb;*.sf2", under the
// filter's name. Empty patterns list every file. Returns nothing when the dialog is cancelled.
std::optional<std::wstring> pick_file(HWND owner, const std::wstring& filter_name, const std::wstring& patterns);

// Asks the user for a folder. Returns nothing when the dialog is cancelled.
std::optional<std::wstring> pick_folder(HWND owner);

}
