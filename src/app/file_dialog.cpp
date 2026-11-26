#include "app/file_dialog.hpp"

#include "util/text_compare.hpp"

#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <filesystem>

using Microsoft::WRL::ComPtr;

namespace tegu {

namespace {

std::optional<std::wstring> item_path(IShellItem* item) {
	PWSTR path = nullptr;
	if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
		return std::nullopt;
	std::wstring result = path;
	CoTaskMemFree(path);
	return result;
}

// Shows the open dialog with the options added to its own, and an optional filter. Returns the
// chosen paths, none when the dialog is cancelled.
std::vector<std::wstring> pick(HWND owner, FILEOPENDIALOGOPTIONS extra, const COMDLG_FILTERSPEC* filter) {
	ComPtr<IFileOpenDialog> dialog;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
		return {};

	DWORD options = 0;
	dialog->GetOptions(&options);
	dialog->SetOptions(options | FOS_FORCEFILESYSTEM | extra);
	if (filter)
		dialog->SetFileTypes(1, filter);
	if (FAILED(dialog->Show(owner)))
		return {};

	std::vector<std::wstring> paths;
	ComPtr<IShellItemArray> items;
	DWORD count = 0;
	if (FAILED(dialog->GetResults(&items)) || FAILED(items->GetCount(&count)))
		return {};
	for (DWORD i = 0; i < count; i++) {
		ComPtr<IShellItem> item;
		if (SUCCEEDED(items->GetItemAt(i, &item))) {
			if (std::optional<std::wstring> path = item_path(item.Get()))
				paths.push_back(std::move(*path));
		}
	}
	return paths;
}

std::optional<std::wstring> pick_one(HWND owner, FILEOPENDIALOGOPTIONS extra, const COMDLG_FILTERSPEC* filter) {
	std::vector<std::wstring> paths = pick(owner, extra, filter);
	if (paths.empty())
		return std::nullopt;
	return std::move(paths.front());
}

}

std::optional<std::wstring> pick_media_file(HWND owner) {
	return pick_one(owner, FOS_FILEMUSTEXIST, nullptr);
}

std::vector<std::wstring> pick_media_files(HWND owner) {
	return pick(owner, FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT, nullptr);
}

std::optional<std::wstring> pick_file(HWND owner, const std::wstring& filter_name, const std::wstring& patterns) {
	COMDLG_FILTERSPEC filter = {filter_name.c_str(), patterns.c_str()};
	return pick_one(owner, FOS_FILEMUSTEXIST, patterns.empty() ? nullptr : &filter);
}

std::optional<std::wstring> pick_folder(HWND owner) {
	return pick_one(owner, FOS_PICKFOLDERS, nullptr);
}

std::optional<std::wstring> pick_save_file(HWND owner, const std::vector<save_type>& types) {
	ComPtr<IFileSaveDialog> dialog;
	if (types.empty() || FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
		return std::nullopt;

	std::vector<std::wstring> patterns;
	for (const save_type& type : types)
		patterns.push_back(L"*." + type.extension);
	std::vector<COMDLG_FILTERSPEC> filters;
	for (size_t i = 0; i < types.size(); i++)
		filters.push_back({types[i].name.c_str(), patterns[i].c_str()});

	DWORD options = 0;
	dialog->GetOptions(&options);
	dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);
	dialog->SetFileTypes(UINT(filters.size()), filters.data());
	dialog->SetDefaultExtension(types.front().extension.c_str());
	if (FAILED(dialog->Show(owner)))
		return std::nullopt;

	ComPtr<IShellItem> item;
	if (FAILED(dialog->GetResult(&item)))
		return std::nullopt;
	std::optional<std::wstring> path = item_path(item.Get());
	if (!path)
		return std::nullopt;

	// A name typed without one of the extensions gets the chosen type's
	std::wstring typed = std::filesystem::path(*path).extension().wstring();
	bool known = std::any_of(types.begin(), types.end(), [&](const save_type& t) { return equal_ignoring_case(typed, L"." + t.extension); });
	if (!known) {
		UINT index = 1;
		dialog->GetFileTypeIndex(&index);
		*path += L"." + types[std::clamp<size_t>(index, 1, types.size()) - 1].extension;
	}
	return path;
}

}
