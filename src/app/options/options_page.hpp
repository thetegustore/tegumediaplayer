#pragma once

#include "settings/settings.hpp"

#include <string_view>

#include <windows.h>

namespace tegu {

// One category of the options window. A page puts its controls on the window, shows the settings
// on them, and writes the user's changes back. A page without options leaves the hooks as they
// are, and shows only its title.
class options_page {
public:
	virtual ~options_page() = default;

	// The page's name in code, such as "general"
	virtual std::string_view id() const = 0;

	// In the category list and above the page
	virtual std::wstring_view title() const = 0;

	// Whether the category list shows the page under the one before it, such as a plugin's settings
	// under Plugins
	virtual bool nested() const { return false; }

	// Makes the page's controls as hidden children of the window.
	virtual void create(HWND /*window*/) {}

	// Places the controls in the area, in the font, after creation, after DPI changes and while the
	// page scrolls. Returns the bottom of the controls, which may be below the area's bottom, and
	// then the page scrolls.
	virtual int layout(const RECT& area, HFONT /*font*/) { return area.top; }

	virtual void show(bool /*visible*/) {}

	// Shows the settings on the controls.
	virtual void load(const settings& /*values*/) {}

	// Writes what the user set on the controls into the settings.
	virtual void store(settings& /*values*/) const {}

	// A control sent WM_COMMAND with the notification code. Returns true when the page acted on it.
	virtual bool command(HWND /*control*/, UINT /*code*/) { return false; }

	// A control sent WM_NOTIFY. Returns true and sets the result when the page acted on it, and sets
	// changed when that changed what the page shows, such as a ticked check box in a list.
	virtual bool notify(const NMHDR& /*header*/, LRESULT& /*result*/, bool& /*changed*/) { return false; }
};

}
