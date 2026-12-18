//    Copyright 2019-2025 namazso <admin@namazso.eu>
//    This file is part of OpenHashTab.
//
//    OpenHashTab is free software: you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation, either version 3 of the License, or
//    (at your option) any later version.
//
//    OpenHashTab is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//    GNU General Public License for more details.
//
//    You should have received a copy of the GNU General Public License
//    along with OpenHashTab.  If not, see <https://www.gnu.org/licenses/>.
#pragma once
#include "Utilities.h"

#include <optional>

// Dialog dark mode using Windows visual style colors. Inactive if dark mode is off or unsupported.
class DarkMode {
public:
  struct Surface {
    COLORREF background;
    COLORREF text;
    utl::UniqueBrush brush;
  };

  struct Palette {
    Surface window;
    Surface edit;
    Surface list;
    Surface dropdown;
    COLORREF header_text;
  };

private:
  std::optional<Palette> _palette;

public:
  explicit DarkMode(bool allowed = true);

  // Call after controls are initialized (list view checkboxes must already be enabled).
  void Apply(HWND dialog) const;

  // Themes non-child windows like tooltips.
  void ApplyToPopup(HWND popup) const;

  // Handles WM_CTLCOLOR* messages; returns FALSE when inactive.
  [[nodiscard]] INT_PTR OnControlColor(UINT msg, HDC dc) const;

  [[nodiscard]] const Surface* Edit() const { return _palette ? &_palette->edit : nullptr; }

  [[nodiscard]] const Surface* List() const { return _palette ? &_palette->list : nullptr; }
};
