// SPDX-FileCopyrightText: 2026 James Rudge
// SPDX-License-Identifier: GPL-3.0-or-later

// The keys that move a knob or a slider, so that they are the same for both.
#pragma once

#include <gtkmm.h>

namespace ampie {

inline bool has(Gdk::ModifierType state, Gdk::ModifierType modifier) { return (state & modifier) == modifier; }

/// Arrows, Page Up/Down, Home, End, and Backspace or Delete to reset. Shift is for
/// fine steps. Returns false for any other key.
template <typename Model>
bool applyKey(Model& model, guint key, Gdk::ModifierType state)
{
    if (has(state, Gdk::ModifierType::CONTROL_MASK) || has(state, Gdk::ModifierType::ALT_MASK))
        return false;
    const bool fine = has(state, Gdk::ModifierType::SHIFT_MASK);
    switch (key) {
    case GDK_KEY_Up:
    case GDK_KEY_KP_Up:
    case GDK_KEY_Right:
    case GDK_KEY_KP_Right:
        model.step(1.0, fine);
        return true;
    case GDK_KEY_Down:
    case GDK_KEY_KP_Down:
    case GDK_KEY_Left:
    case GDK_KEY_KP_Left:
        model.step(-1.0, fine);
        return true;
    case GDK_KEY_Page_Up:
    case GDK_KEY_KP_Page_Up:
        model.page(1.0);
        return true;
    case GDK_KEY_Page_Down:
    case GDK_KEY_KP_Page_Down:
        model.page(-1.0);
        return true;
    case GDK_KEY_Home:
    case GDK_KEY_KP_Home:
        model.set(model.info().min);
        return true;
    case GDK_KEY_End:
    case GDK_KEY_KP_End:
        model.set(model.info().max);
        return true;
    case GDK_KEY_BackSpace:
    case GDK_KEY_Delete:
    case GDK_KEY_KP_Delete:
        model.reset();
        return true;
    default:
        return false;
    }
}

}  // namespace ampie
