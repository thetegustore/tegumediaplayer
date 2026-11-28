#pragma once

#include "app/options/option_rows.hpp"
#include "app/theme/window_theme.hpp"
#include "export/export_job.hpp"
#include "settings/app_state.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

namespace tegu {

// The window for exporting the open file's audio to a file: the format, the file, and the quality,
// sample rate and channels the format takes. The export runs while the window stays open, with its
// progress, and the window doesn't block its owner. Like the options window, it gets its keys
// through IsDialogMessage.
class export_window {
public:
	struct input {
		export_job::source_factory source;  // opens the audio to export
		std::wstring source_path;           // of the file, which an export must not replace
		pcm_source::format source_format;   // of the audio, which the lists name for the source's choice
		std::vector<export_format> formats; // that the plugins' encoders write, at least one
		export_choices choices;             // the last ones, which the window shows again
	};

	struct callbacks {
		// The user started an export with these choices
		std::function<void(const export_choices& choices)> remember;

		// How the audio mixes to other speakers, asked as an export starts. Without it, the mix has
		// the default options.
		std::function<mix_options()> mix;

		// The window closed, and the callback may destroy the export_window
		std::function<void()> closed;
	};

	// Children other than the IDOK and IDCANCEL buttons
	enum control_id : int {
		progress_id = 100,
		status_id = 101,
	};

	// Posted to the window when the export ends
	static constexpr UINT finished_message = WM_APP + 1;

	export_window() = default;
	~export_window();

	export_window(const export_window&) = delete;
	export_window& operator=(const export_window&) = delete;

	// Makes the window, hidden, over the owner
	bool create(HINSTANCE instance, HWND owner, input values, callbacks cb);

	HWND hwnd() const { return m_hwnd; }

	// Shows the window in front of its owner, with the keyboard on it.
	void show();

	// Shows the window in the dark or the light color mode. It starts light.
	void apply_theme(bool dark) { m_theme.apply(m_hwnd, dark); }

	// Whether an export runs
	bool exporting() const { return m_job != nullptr; }

private:
	LRESULT handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

	// The format on show, which is never null
	const export_format& current_format() const;

	// Fills the quality, sample rate and channels lists with what the format takes
	void fill_format_lists(const export_choices& choices);
	void change_format();
	void browse();
	void start();
	void finish();
	void update_progress();
	void set_status(const std::wstring& text);
	void set_busy(bool busy);
	void update_fonts();
	void layout();
	export_choices shown_choices() const;
	std::optional<int> shown_rate() const; // from the rate box, nothing for text that isn't a rate
	std::string shown_layout() const;

	HINSTANCE m_instance = nullptr;
	HWND m_hwnd = nullptr;
	option_rows m_rows;
	HWND m_format = nullptr;
	HWND m_file = nullptr;
	HWND m_browse = nullptr;
	HWND m_quality = nullptr;
	HWND m_rate = nullptr;
	HWND m_channels = nullptr;
	HWND m_progress = nullptr;
	HWND m_status = nullptr;
	HWND m_export = nullptr;
	HWND m_cancel = nullptr;
	HFONT m_font = nullptr;

	std::string m_listed_format; // the ID of the format the lists hold the choices of
	std::vector<int> m_rates;    // the sample rate of each item of the list, 0 for the source's
	std::vector<std::string_view> m_layouts; // the name in tegu/layouts.h of each item's layout, empty for the source's

	input m_input;
	callbacks m_cb;
	window_theme m_theme;
	std::unique_ptr<export_job> m_job;
	std::filesystem::path m_target;
};

}
