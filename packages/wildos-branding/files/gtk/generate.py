#!/usr/bin/env python3
"""Builds the Loomra OS GTK theme, for GTK 3 and GTK 4 apps, from the tokens.

    python3 generate.py

It writes WildOS/gtk-3.0 and WildOS/gtk-4.0, each with gtk.css (light) and
gtk-dark.css (dark), and the small glyphs in WildOS/assets. The output is
committed, so the package build does not run this; it needs picosvg, as
tools/icon-theme.py does, whose outlining it borrows for the glyphs.

Colours come from KDE, as Breeze GTK's do. kde-gtk-config writes the colour
scheme and accent to ~/.config/gtk-3.0/colors.css and gtk-4.0/colors.css as
"@define-color <role>_breeze" lines and imports that file from the user's
gtk.css, which GTK loads above any theme, so the names below take the
scheme's values and its GTK module reloads them when the scheme or accent
changes. The values written here are only a fallback, the WildOS and
WildOSLight schemes. kde-gtk-config also sets gtk-application-prefer-dark-
theme from the scheme, which picks gtk-dark.css; the two files differ only
in the translucent layers, which follow Style.qml in wildos-ui: white
layers on dark Mica, grey ones on light.

Sizes, radii and the window buttons follow WildOS.UI and the Kvantum and
Aurorae themes next door, so GTK apps sit beside Qt apps without a seam.
Lines starting "3|" are GTK 3 only, "4|" GTK 4 only.
"""

import importlib.util
import os
import re
from pathlib import Path
from string import Template

HERE = Path(__file__).resolve().parent
OUT = HERE / "WildOS"


def icon_tool():
    spec = importlib.util.spec_from_file_location(
        "icon_theme", HERE.parent.parent / "tools" / "icon-theme.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


# Glyphs drawn on a 24 unit grid at 16 px, as the Loomra OS symbolic icons
# are. GTK recolours them with the widget's colour (-gtk-recolor), but only
# files named -symbolic.svg.
GLYPHS = {
    # The CheckBox tick and dash (wildos-ui CheckBox.qml).
    "check": '<path d="M6 12.5l4 4 8-9" stroke-width="2.2"/>',
    "dash": '<path d="M7.5 12h9" stroke-width="2.6"/>',
    "pan-down": '<path d="M7 9.5l5 5 5-5" stroke-width="1.8"/>',
    "pan-up": '<path d="M7 14.5l5-5 5 5" stroke-width="1.8"/>',
    "pan-start": '<path d="M14.5 7l-5 5 5 5" stroke-width="1.8"/>',
    "pan-end": '<path d="M9.5 7l5 5-5 5" stroke-width="1.8"/>',
}


def layer_values(dark):
    """The translucent layers of Style.qml for one scheme. In dark mode a
    layer is the scheme's ink (white) at an alpha; in light mode it is
    rgba(46,48,52) at three quarters of it (Style.tone)."""
    def tone(a):
        return "alpha(@theme_fg_color_breeze, %s)" % fmt(a) if dark else "rgba(46, 48, 52, %s)" % fmt(a * 0.75)

    def layer(dark_a, light_white, light_a):
        if dark:
            return "alpha(@theme_fg_color_breeze, %s)" % fmt(dark_a)
        return "rgba(%s, %s)" % ("255, 255, 255" if light_white else "0, 0, 0", fmt(light_a))

    v = {
        "control": tone(0.06),
        "hover": layer(0.084, True, 0.5),
        "pressed": tone(0.12),
        "selected": layer(0.061, False, 0.037),
        "soft": tone(0.05),
        "tab": tone(0.07),
        "card": layer(0.051, True, 0.72),
        "border_control": tone(0.16),
        "border_field": tone(0.10),
        "border_menu": tone(0.14),
        "divider": tone(0.06),
        "window_edge": layer(0.093, False, 0.18),
        "thumb": tone(0.30),
        "thumb_pressed": tone(0.45),
        "track": tone(0.12),
        "progress_track": tone(0.10),
        "title_hover": "alpha(@theme_fg_color_breeze, 0.09)",
        "title_pressed": "alpha(@theme_fg_color_breeze, 0.05)",
    }
    if dark:
        v.update({
            "muted": "alpha(@theme_fg_color_breeze, 0.786)",
            "placeholder": "alpha(@theme_fg_color_breeze, 0.545)",
            "disabled": "alpha(@theme_fg_color_breeze, 0.40)",
            "accent_hover": "shade(@theme_selected_bg_color_breeze, 1.08)",
            "accent_pressed": "shade(@theme_selected_bg_color_breeze, 0.92)",
            # Glacier's dark accent text is the accent 40% of the way to white.
            "accent_text": "mix(@theme_selected_bg_color_breeze, white, 0.4)",
            # Selected text is a solid deep accent under white text, as in
            # Windows and wildos-ui: a 30% tint of KDE's selection colour,
            # itself the accent darkened, barely showed (#249). KDE's
            # selection colour is never lighter than rgb(193,193,193), so
            # 40% black keeps white text on it at 4.5:1 or more.
            "text_selection": "mix(@theme_selected_bg_color_breeze, black, 0.4)",
            "text_selection_fg": "#ffffff",
            "view_selected": "alpha(@theme_selected_bg_color_breeze, 0.30)",
            "row_selected": "alpha(@theme_selected_bg_color_breeze, 0.20)",
            "row_selected_hover": "alpha(@theme_selected_bg_color_breeze, 0.26)",
            "focus": "alpha(@theme_selected_bg_color_breeze, 0.9)",
            "field": "rgba(9, 11, 15, 0.35)",
            "toggle_off": "rgba(238, 241, 248, 0.55)",
            "knob_off": "#eef1f8",
            "radio_ring": "rgba(238, 241, 248, 0.6)",
            "accent_dot": "#1a1c20",
            # The menu glass, rgb(35,37,41) on the stock dark window.
            "menu": "mix(@theme_bg_color_breeze, @theme_fg_color_breeze, 0.045)",
            "shadow": "rgba(10, 12, 16, 0.45)",
            "shadow_menu": "rgba(10, 12, 16, 0.60)",
            "danger": "#f28b82",
            "warning": "#f2c46b",
            "success": "#a8ecc8",
            "danger_soft": "rgba(242, 139, 130, 0.14)",
            "warning_soft": "rgba(242, 196, 107, 0.12)",
            "success_soft": "rgba(110, 210, 160, 0.16)",
        })
    else:
        v.update({
            "muted": "alpha(@theme_fg_color_breeze, 0.75)",
            "placeholder": "alpha(@theme_fg_color_breeze, 0.6)",
            "disabled": "alpha(@theme_fg_color_breeze, 0.38)",
            "accent_hover": "shade(@theme_selected_bg_color_breeze, 0.92)",
            "accent_pressed": "shade(@theme_selected_bg_color_breeze, 0.84)",
            "accent_text": "shade(@theme_selected_bg_color_breeze, 0.88)",
            "text_selection": "alpha(@theme_selected_bg_color_breeze, 0.24)",
            "text_selection_fg": "@theme_text_color_breeze",
            "view_selected": "alpha(@theme_selected_bg_color_breeze, 0.24)",
            "row_selected": "alpha(@theme_selected_bg_color_breeze, 0.16)",
            "row_selected_hover": "alpha(@theme_selected_bg_color_breeze, 0.22)",
            "focus": "alpha(@theme_selected_bg_color_breeze, 0.9)",
            "field": "rgba(255, 255, 255, 0.7)",
            "toggle_off": "rgba(46, 48, 52, 0.413)",
            "knob_off": "#34363a",
            "radio_ring": "rgba(46, 48, 52, 0.45)",
            "accent_dot": "#ffffff",
            # The menu glass, rgb(240,240,240) on the stock light window.
            "menu": "mix(@theme_bg_color_breeze, @theme_fg_color_breeze, 0.013)",
            "shadow": "rgba(36, 38, 42, 0.18)",
            "shadow_menu": "rgba(36, 38, 42, 0.24)",
            "danger": "#c5372c",
            "warning": "#9a6400",
            "success": "#1d7a4c",
            "danger_soft": "rgba(197, 55, 44, 0.10)",
            "warning_soft": "rgba(154, 100, 0, 0.10)",
            "success_soft": "rgba(29, 122, 76, 0.12)",
        })
    return v


# kde-gtk-config's names, with the WildOS and WildOSLight schemes' values.
FALLBACK = {
    True: {
        "theme_bg_color_breeze": "#181a22",
        "theme_fg_color_breeze": "#ffffff",
        "theme_base_color_breeze": "#14151b",
        "theme_text_color_breeze": "#ffffff",
        "theme_selected_bg_color_breeze": "#8fb4ff",
        "theme_selected_fg_color_breeze": "#0f1530",
        "theme_titlebar_foreground_breeze": "#ffffff",
        "theme_titlebar_foreground_backdrop_breeze": "#cdced0",
        "tooltip_background_breeze": "#232529",
        "tooltip_text_breeze": "#ffffff",
        "link_color_breeze": "#b9cfff",
        "link_visited_color_breeze": "#c4b2ff",
    },
    False: {
        "theme_bg_color_breeze": "#f3f3f3",
        "theme_fg_color_breeze": "#1a1a1a",
        "theme_base_color_breeze": "#fbfbfb",
        "theme_text_color_breeze": "#1a1a1a",
        "theme_selected_bg_color_breeze": "#3563d8",
        "theme_selected_fg_color_breeze": "#ffffff",
        "theme_titlebar_foreground_breeze": "#1a1a1a",
        "theme_titlebar_foreground_backdrop_breeze": "#606060",
        "tooltip_background_breeze": "#f9f9f9",
        "tooltip_text_breeze": "#1a1a1a",
        "link_color_breeze": "#2a55c4",
        "link_visited_color_breeze": "#6a4bc4",
    },
}


def fmt(x):
    return ("%.3f" % x).rstrip("0").rstrip(".")


def header(dark):
    lines = ["/* Loomra OS GTK theme, %s. Generated by generate.py; edit that, not this. */" % ("dark" if dark else "light"), ""]
    for k, val in FALLBACK[dark].items():
        lines.append("@define-color %s %s;" % (k, val))
    lines.append("")
    # The names GTK apps and older themes look up.
    for name, src in [
        ("theme_bg_color", "theme_bg_color_breeze"),
        ("theme_fg_color", "theme_fg_color_breeze"),
        ("theme_base_color", "theme_base_color_breeze"),
        ("theme_text_color", "theme_text_color_breeze"),
        ("theme_selected_bg_color", "theme_selected_bg_color_breeze"),
        ("theme_selected_fg_color", "theme_selected_fg_color_breeze"),
        ("insensitive_bg_color", "theme_bg_color_breeze"),
        ("theme_unfocused_bg_color", "theme_bg_color_breeze"),
        ("theme_unfocused_fg_color", "theme_fg_color_breeze"),
        ("theme_unfocused_base_color", "theme_base_color_breeze"),
        ("theme_unfocused_text_color", "theme_text_color_breeze"),
        ("theme_unfocused_selected_bg_color", "theme_selected_bg_color_breeze"),
        ("theme_unfocused_selected_fg_color", "theme_selected_fg_color_breeze"),
        ("theme_tooltip_bg_color", "tooltip_background_breeze"),
        ("theme_tooltip_fg_color", "tooltip_text_breeze"),
        ("link_color", "link_color_breeze"),
        # libadwaita's names, which plain GTK 4 apps borrow too.
        ("accent_bg_color", "theme_selected_bg_color_breeze"),
        ("accent_fg_color", "theme_selected_fg_color_breeze"),
        ("window_bg_color", "theme_bg_color_breeze"),
        ("window_fg_color", "theme_fg_color_breeze"),
        ("view_bg_color", "theme_base_color_breeze"),
        ("view_fg_color", "theme_text_color_breeze"),
        ("headerbar_bg_color", "theme_bg_color_breeze"),
        ("headerbar_fg_color", "theme_titlebar_foreground_breeze"),
    ]:
        lines.append("@define-color %s @%s;" % (name, src))
    v = layer_values(dark)
    lines.append("")
    for k, val in v.items():
        lines.append("@define-color wos_%s %s;" % (k, val))
    lines += [
        "@define-color insensitive_fg_color @wos_disabled;",
        "@define-color borders @wos_border_control;",
        "@define-color unfocused_borders @wos_border_control;",
        "@define-color warning_color @wos_warning;",
        "@define-color error_color @wos_danger;",
        "@define-color success_color @wos_success;",
        "@define-color accent_color @wos_accent_text;",
        "@define-color popover_bg_color @wos_menu;",
        "@define-color card_bg_color @wos_card;",
        "@define-color destructive_color @wos_danger;",
        "",
    ]
    return "\n".join(lines)


CSS = r"""
/* Base */

* {
3|  -GtkScrollbar-has-backward-stepper: false;
3|  -GtkScrollbar-has-forward-stepper: false;
3|  -GtkToolButton-icon-spacing: 6;
3|  -GtkTextView-error-underline-color: @wos_danger;
3|  -GtkWidget-text-handle-width: 20;
3|  -GtkWidget-text-handle-height: 24;
3|  -GtkDialog-button-spacing: 8;
3|  -GtkDialog-action-area-border: 0;
3|  -gtk-secondary-caret-color: @theme_selected_bg_color_breeze;
3|  -gtk-outline-radius: 8px;
  padding: 0;
3|  outline-color: @wos_focus;
3|  outline-style: solid;
3|  outline-offset: -2px;
3|  outline-width: 2px;
4|  outline: 0 solid transparent;
4|  outline-offset: -2px;
}

4|*:focus-visible { outline: 2px solid @wos_focus; }
4|text:focus-visible, entry > text, spinbutton > text, text { outline-width: 0; }

.background {
  color: @theme_fg_color_breeze;
  background-color: @theme_bg_color_breeze;
}

3|*:disabled { -gtk-icon-effect: dim; }

.gtkstyle-fallback {
  color: @theme_fg_color_breeze;
  background-color: @theme_bg_color_breeze;
}

.gtkstyle-fallback:hover { background-color: @wos_hover; }
.gtkstyle-fallback:active { background-color: @wos_pressed; }
.gtkstyle-fallback:disabled { color: @wos_disabled; }
.gtkstyle-fallback:selected { color: @theme_selected_fg_color_breeze; background-color: @theme_selected_bg_color_breeze; }

.view, .view text, textview text, iconview, gridview, columnview.view {
  color: @theme_text_color_breeze;
  background-color: @theme_base_color_breeze;
}

.view:disabled, textview text:disabled { color: @wos_disabled; }

.view:selected, .view:selected:focus, iconview:selected, gridview > child:selected {
  color: @theme_text_color_breeze;
  background-color: @wos_view_selected;
}

textview text selection, label selection, entry selection, text selection, spinbutton selection {
  color: @wos_text_selection_fg;
  background-color: @wos_text_selection;
}

iconview:selected, gridview > child:selected { border-radius: 6px; }

textview border { background-color: transparent; }

.rubberband, rubberband {
  border: 1px solid @theme_selected_bg_color_breeze;
  background-color: alpha(@theme_selected_bg_color_breeze, 0.2);
}

flowbox > flowboxchild { padding: 3px; border-radius: 6px; }
flowbox > flowboxchild:selected { background-color: @wos_row_selected; }

label { caret-color: currentColor; }
label:disabled { color: @wos_disabled; }
.dim-label, label.dim-label, label.separator { color: @wos_muted; }
3|.dim-label:disabled { color: @wos_disabled; }

/* Text sizes Loomra OS apps use for headings */
.title-1, .large-title { font-size: 28px; font-weight: 600; }
.title-2 { font-size: 22px; font-weight: 600; }
.title-3 { font-size: 18px; font-weight: 600; }
.title-4, .heading { font-size: 15px; font-weight: 600; }
.caption { font-size: 12px; }
.caption-heading { font-size: 12px; font-weight: 600; }

assistant .sidebar { padding: 6px; border-right: 1px solid @wos_divider; }
assistant .sidebar label { padding: 6px 12px; border-radius: 6px; }
assistant .sidebar label.highlight { background-color: @wos_selected; font-weight: 600; }

/* Spinners and progress */

spinner { background: none; opacity: 0; -gtk-icon-source: -gtk-icontheme("process-working-symbolic"); color: @theme_selected_bg_color_breeze; }
spinner:checked { opacity: 1; animation: wos-spin 1s linear infinite; }
spinner:checked:disabled { opacity: 0.5; }
@keyframes wos-spin { to { -gtk-icon-transform: rotate(1turn); } }

progressbar { color: @wos_muted; font-size: smaller; }
progressbar.horizontal trough, progressbar.horizontal progress { min-height: 4px; }
progressbar.vertical trough, progressbar.vertical progress { min-width: 4px; }
progressbar.horizontal > trough { min-width: 120px; }
progressbar.vertical > trough { min-height: 80px; }
progressbar trough { border: none; border-radius: 2px; background-color: @wos_progress_track; }
progressbar progress { border: none; border-radius: 2px; background-color: @theme_selected_bg_color_breeze; }
progressbar.osd { min-width: 3px; min-height: 3px; background-color: transparent; }
progressbar.osd trough { border-radius: 0; background-color: transparent; }
progressbar.osd progress { border-radius: 0; }
progressbar trough.empty progress { all: unset; }

levelbar.horizontal block { min-height: 4px; }
levelbar.vertical block { min-width: 4px; }
levelbar.horizontal.discrete block { min-width: 24px; margin: 0 1px; }
levelbar.vertical.discrete block { min-height: 24px; margin: 1px 0; }
levelbar trough { border: none; padding: 0; border-radius: 2px; background-color: @wos_progress_track; }
levelbar block { border: none; border-radius: 2px; }
levelbar block.low { background-color: @wos_warning; }
levelbar block.high, levelbar block:not(.empty) { background-color: @theme_selected_bg_color_breeze; }
levelbar block.full { background-color: @wos_success; }
levelbar block.empty { background-color: transparent; }

/* Entries */

entry, spinbutton:not(.vertical) {
  min-height: 34px;
  padding-left: 11px;
  padding-right: 11px;
  border: 1px solid @wos_border_field;
  border-radius: 8px;
  color: @theme_text_color_breeze;
  background-color: @wos_field;
  box-shadow: none;
  caret-color: @theme_text_color_breeze;
3|  transition: border-color 150ms ease-out;
}

entry image { color: @wos_muted; }
entry image.left { margin-right: 6px; }
entry image.right { margin-left: 6px; }
4|entry.search > image:first-child { margin-right: 6px; }
entry image:hover { color: @theme_fg_color_breeze; }
entry.flat, entry.flat:focus { min-height: 0; padding: 2px; border-color: transparent; border-radius: 0; background-color: transparent; }
entry:focus, entry:focus-within, spinbutton:focus-within:not(.vertical), spinbutton:focus:not(.vertical) { border-color: alpha(@theme_selected_bg_color_breeze, 0.75); outline: none; }
entry:disabled, spinbutton:disabled { color: @wos_disabled; background-color: transparent; }
entry.error, entry.warning.error { border-color: @wos_danger; color: @wos_danger; }
entry.warning { border-color: @wos_warning; }
entry.success { border-color: @wos_success; }
entry placeholder, entry > text > placeholder, text placeholder { color: @wos_placeholder; }
3|entry progress { margin: 2px -6px; border-style: none none solid; border-width: 2px; border-color: @theme_selected_bg_color_breeze; background-color: transparent; background-image: none; border-radius: 0; box-shadow: none; }
4|entry > progress { margin: 2px -6px; }
4|entry > progress > trough > progress { min-height: 2px; background-color: @theme_selected_bg_color_breeze; border-radius: 0; }
entry block-cursor { color: @theme_base_color_breeze; background-color: @theme_text_color_breeze; }

treeview entry, treeview entry:focus { min-height: 0; padding: 2px 4px; border-radius: 4px; background-color: @theme_base_color_breeze; }

/* Buttons */

button {
  min-height: 20px;
  min-width: 16px;
  padding: 7px 14px;
  border: 1px solid @wos_border_control;
  border-radius: 8px;
  color: @theme_fg_color_breeze;
  background-color: @wos_control;
  background-image: none;
  box-shadow: none;
  text-shadow: none;
3|  -gtk-icon-shadow: none;
3|  transition: background-color 150ms ease-out, border-color 150ms ease-out;
}

button:hover { background-color: @wos_hover; }
button:active, button:checked:active { background-color: @wos_pressed; }
button:disabled { color: @wos_disabled; background-color: transparent; border-color: @wos_divider; }
button:focus-visible, button:focus { outline-offset: -2px; }

button:checked {
  color: @theme_selected_fg_color_breeze;
  background-color: @theme_selected_bg_color_breeze;
  border-color: @theme_selected_bg_color_breeze;
}

button:checked:hover { background-color: @wos_accent_hover; border-color: @wos_accent_hover; }
button:checked:active { background-color: @wos_accent_pressed; border-color: @wos_accent_pressed; }
button:checked:disabled { color: @wos_disabled; background-color: @wos_pressed; border-color: transparent; }

button.image-button { min-width: 20px; padding: 7px; }
button.text-button.image-button { padding: 7px 14px; }
3|button.text-button.image-button label:first-child { margin-left: 6px; }
3|button.text-button.image-button label:last-child { margin-right: 0; }
3|button.text-button.image-button image:first-child { margin-right: 6px; }
button.small-button, .small-button button, toolbar button, .toolbar button { min-height: 16px; padding: 5px 10px; }
button.circular { border-radius: 9999px; padding: 7px; }

button.suggested-action, button.default, button.default:focus {
  color: @theme_selected_fg_color_breeze;
  background-color: @theme_selected_bg_color_breeze;
  border-color: @theme_selected_bg_color_breeze;
  font-weight: 600;
}

button.suggested-action:hover, button.default:hover { background-color: @wos_accent_hover; border-color: @wos_accent_hover; }
button.suggested-action:active, button.default:active { background-color: @wos_accent_pressed; border-color: @wos_accent_pressed; }
button.suggested-action:disabled, button.default:disabled { color: @wos_disabled; background-color: @wos_control; border-color: transparent; }

button.destructive-action { color: @wos_danger; }
button.destructive-action:disabled { color: @wos_disabled; }

button.flat, button.flat:not(:hover):not(:active):not(:checked), modelbutton.flat, .app-notification button.flat,
popover button.flat, button.sidebar-button, toolbar button, .toolbar button, .inline-toolbar button, actionbar button.flat {
  border-color: transparent;
  background-color: transparent;
}

button.flat:hover, toolbar button:hover, .toolbar button:hover, button.sidebar-button:hover { background-color: @wos_hover; border-color: transparent; }
button.flat:active, toolbar button:active, .toolbar button:active, button.sidebar-button:active { background-color: @wos_pressed; border-color: transparent; }
button.flat:checked, toolbar button:checked, .toolbar button:checked {
  color: @theme_fg_color_breeze;
  background-color: @wos_selected;
  border-color: transparent;
}
button.flat:disabled { background-color: transparent; border-color: transparent; }

button.link, button.link:hover, button.link:active { padding: 2px 4px; border-color: transparent; background-color: transparent; }
*:link, button.link, button.link > label { color: @wos_accent_text; }
*:link:hover, button.link:hover > label { text-decoration-line: underline; }
*:visited, button.link:visited > label { color: @link_visited_color_breeze; }
*:link:selected { color: @theme_text_color_breeze; }

button.color { padding: 4px; }
3|button.color colorswatch:only-child { border-radius: 4px; }
4|button.color > colorswatch:only-child, button.color > colorswatch:only-child > overlay { border-radius: 4px; }

/* Linked groups share their edges */

.linked:not(.vertical) > button, .linked:not(.vertical) > entry, .linked:not(.vertical) > combobox > box > button.combo,
.linked:not(.vertical) > spinbutton:not(.vertical), .linked:not(.vertical) > dropdown > button { border-radius: 0; }
.linked:not(.vertical) > :first-child, .linked:not(.vertical) > combobox:first-child > box > button.combo,
.linked:not(.vertical) > dropdown:first-child > button { border-top-left-radius: 8px; border-bottom-left-radius: 8px; }
.linked:not(.vertical) > :last-child, .linked:not(.vertical) > combobox:last-child > box > button.combo,
.linked:not(.vertical) > dropdown:last-child > button { border-top-right-radius: 8px; border-bottom-right-radius: 8px; }
.linked:not(.vertical) > button:not(:last-child), .linked:not(.vertical) > entry:not(:last-child) { border-right-style: none; }
.linked.vertical > button, .linked.vertical > entry { border-radius: 0; }
.linked.vertical > :first-child { border-top-left-radius: 8px; border-top-right-radius: 8px; }
.linked.vertical > :last-child { border-bottom-left-radius: 8px; border-bottom-right-radius: 8px; }
.linked.vertical > button:not(:last-child), .linked.vertical > entry:not(:last-child) { border-bottom-style: none; }

stackswitcher > button, .stack-switcher > button { padding: 7px 16px; }
stackswitcher > button:checked, .stack-switcher > button:checked { font-weight: 600; }

/* Combo boxes and drop-downs */

3|combobox arrow { -gtk-icon-source: -gtk-recolor(url("../assets/pan-down-symbolic.svg")); min-width: 16px; min-height: 16px; color: @wos_muted; }
4|dropdown arrow, combobox arrow { -gtk-icon-source: -gtk-recolor(url("../assets/pan-down-symbolic.svg")); min-width: 16px; min-height: 16px; color: @wos_muted; }
3|combobox button.combo { padding-left: 12px; padding-right: 10px; }
3|combobox button.combo cellview:dir(ltr) { margin-left: 0; }
3|combobox box > entry + button.combo { padding: 7px 10px; }
combobox menu menuitem { min-height: 26px; padding: 4px 12px; }
4|dropdown > button > box, combobox > button > box { border-spacing: 6px; }
4|dropdown popover.menu listview > row, combobox popover.menu listview > row { min-height: 32px; padding: 0 10px; border-radius: 7px; }

/* Spin buttons */

spinbutton:not(.vertical) { padding: 0; }
3|spinbutton:not(.vertical) entry { min-width: 28px; margin: 0; padding-left: 11px; border: none; border-radius: 0; background: none; box-shadow: none; }
4|spinbutton:not(.vertical) > text { min-width: 28px; margin: 0; padding-left: 11px; }
spinbutton:not(.vertical) button { min-width: 20px; min-height: 20px; margin: 4px 4px 4px 0; padding: 3px; border: none; border-radius: 6px; color: @wos_muted; background-color: transparent; }
spinbutton:not(.vertical) button:hover { color: @theme_fg_color_breeze; background-color: @wos_hover; }
spinbutton:not(.vertical) button:active { background-color: @wos_pressed; }
spinbutton:not(.vertical) button:disabled { color: @wos_disabled; background-color: transparent; }
spinbutton.vertical button { min-height: 28px; min-width: 28px; padding: 0; }
spinbutton.vertical button.up { border-bottom-left-radius: 0; border-bottom-right-radius: 0; }
spinbutton.vertical button.down { border-top-left-radius: 0; border-top-right-radius: 0; }
3|spinbutton.vertical entry { min-height: 32px; min-width: 32px; padding: 0; border-radius: 0; }
4|spinbutton.vertical > text { min-height: 32px; min-width: 32px; padding: 0; border: 1px solid @wos_border_field; background-color: @wos_field; }

/* Check boxes, radio buttons and switches (CheckBox, RadioButton, Toggle) */

check, radio {
  min-width: 17px;
  min-height: 17px;
  margin: 0 8px 0 0;
  border: 1.5px solid @wos_toggle_off;
  border-radius: 6px;
  color: transparent;
  background-color: transparent;
  background-image: none;
  box-shadow: none;
  -gtk-icon-source: none;
3|  transition: background-color 150ms ease-out, border-color 150ms ease-out;
}

check:dir(rtl), radio:dir(rtl) { margin: 0 0 0 8px; }
3|checkbutton.text-button, radiobutton.text-button { padding: 4px 2px; }
4|checkbutton { padding: 4px 2px; border-spacing: 0; }
check:only-child, radio:only-child, treeview.view check, treeview.view radio, .view check, .view radio, list check, list radio { margin: 0; }
check:hover, radio:hover { background-color: @wos_hover; }
check:active, radio:active { background-color: @wos_pressed; }

check:checked, check:indeterminate {
  border-color: @theme_selected_bg_color_breeze;
  color: @theme_selected_fg_color_breeze;
  background-color: @theme_selected_bg_color_breeze;
}

check:checked { -gtk-icon-source: -gtk-recolor(url("../assets/check-symbolic.svg")); }
check:indeterminate { -gtk-icon-source: -gtk-recolor(url("../assets/dash-symbolic.svg")); }
check:checked:hover, check:indeterminate:hover { border-color: @wos_accent_hover; background-color: @wos_accent_hover; }
check:checked:active, check:indeterminate:active { border-color: @wos_accent_pressed; background-color: @wos_accent_pressed; }
4|check { -gtk-icon-size: 16px; }

radio { min-width: 13px; min-height: 13px; border-radius: 9999px; border-color: @wos_radio_ring; }
4|radio { -gtk-icon-size: 12px; }
/* The accent ring is a shadow, so a checked radio keeps the size of a clear one. */
radio:checked, radio:indeterminate {
  min-width: 16px;
  min-height: 16px;
  border-width: 0;
  background-color: @wos_accent_dot;
  box-shadow: inset 0 0 0 5px @theme_selected_bg_color_breeze;
}
radio:checked:hover { background-color: @wos_accent_dot; box-shadow: inset 0 0 0 5px @wos_accent_hover; }
radio:checked:active { background-color: @wos_accent_dot; box-shadow: inset 0 0 0 6px @wos_accent_pressed; }

check:disabled, radio:disabled { border-color: @wos_disabled; background-color: transparent; }
check:checked:disabled, check:indeterminate:disabled { border-color: transparent; color: @wos_disabled; background-color: @wos_pressed; }
radio:checked:disabled { background-color: @wos_disabled; box-shadow: inset 0 0 0 5px @wos_pressed; }

menu menuitem check, menu menuitem radio, popover modelbutton check, popover modelbutton radio {
  min-width: 16px;
  min-height: 16px;
  margin: 0 8px 0 0;
  border: none;
  border-radius: 0;
  background-color: transparent;
}
menu menuitem check:checked, popover modelbutton check:checked { border: none; color: @wos_accent_text; background-color: transparent; -gtk-icon-source: -gtk-recolor(url("../assets/check-symbolic.svg")); }
menu menuitem radio:checked, popover modelbutton radio:checked { min-width: 6px; min-height: 6px; margin: 5px 13px 5px 5px; border: none; border-radius: 9999px; box-shadow: none; background-color: @theme_selected_bg_color_breeze; }
menu menuitem check:hover, menu menuitem radio:hover, popover modelbutton check:hover, popover modelbutton radio:hover { background-color: transparent; }

switch {
  min-width: 39px;
  min-height: 21px;
  border: 1.5px solid @wos_toggle_off;
  border-radius: 9999px;
  color: transparent;
  background-color: transparent;
  background-image: none;
  box-shadow: none;
  font-size: 0;
3|  transition: background-color 150ms ease-out, border-color 150ms ease-out;
}

switch:hover { background-color: @wos_hover; }
switch:checked { border-color: @theme_selected_bg_color_breeze; background-color: @theme_selected_bg_color_breeze; }
switch:checked:hover { border-color: @wos_accent_hover; background-color: @wos_accent_hover; }
switch:disabled { border-color: @wos_disabled; background-color: transparent; }
switch:checked:disabled { border-color: transparent; background-color: @wos_pressed; }
4|switch > image { color: transparent; }

switch slider {
  min-width: 13px;
  min-height: 13px;
  margin: 4px;
  border: none;
  border-radius: 9999px;
  background-color: @wos_knob_off;
  background-image: none;
  box-shadow: none;
3|  transition: all 120ms ease-out;
}

switch:active slider { min-width: 16px; }
switch:checked slider { background-color: @wos_accent_dot; }
switch:disabled slider { background-color: @wos_disabled; }

/* Sliders (Slider) */

scale { min-height: 16px; min-width: 16px; padding: 10px; }
scale.horizontal trough { min-height: 6px; }
scale.vertical trough { min-width: 6px; }

scale trough {
  border: 1px solid @wos_track;
  border-radius: 4px;
  background-color: transparent;
}

scale highlight, scale fill {
  border: none;
  border-radius: 3px;
  background-color: @theme_selected_bg_color_breeze;
}

scale fill { background-color: @wos_track; }
scale.horizontal highlight, scale.horizontal fill { margin: 0; }

scale slider {
  min-width: 16px;
  min-height: 16px;
  margin: -6px;
  border: none;
  border-radius: 9999px;
  background-color: @theme_selected_bg_color_breeze;
  background-image: none;
  box-shadow: none;
3|  transition: background-color 150ms ease-out;
}

scale slider:hover { background-color: @wos_accent_hover; }
scale slider:active { background-color: @wos_accent_pressed; }
scale:disabled trough, scale trough:disabled { border-color: @wos_divider; }
scale:disabled highlight, scale highlight:disabled, scale:disabled slider, scale slider:disabled { background-color: @wos_disabled; }
scale marks, scale value { color: @wos_muted; font-size: smaller; }
scale.horizontal marks.top { margin-bottom: 6px; }
scale.horizontal marks.bottom { margin-top: 6px; }
scale.vertical marks.top { margin-right: 6px; }
scale.vertical marks.bottom { margin-left: 6px; }
scale indicator { background-color: @wos_track; color: @wos_track; }
scale.horizontal indicator { min-height: 4px; min-width: 1px; }
scale.vertical indicator { min-height: 1px; min-width: 4px; }

/* Scroll bars: a 3px thumb that widens to 6px under the pointer (ScrollBar) */

scrollbar {
  border: none;
  background-color: transparent;
  background-image: none;
3|  transition: all 200ms ease-out;
}

scrollbar.vertical { min-width: 10px; }
scrollbar.horizontal { min-height: 10px; }
scrollbar trough { border: none; background-color: transparent; }
scrollbar button { min-width: 0; min-height: 0; padding: 0; border: none; background: none; -gtk-icon-source: none; color: transparent; }

scrollbar slider {
  min-width: 6px;
  min-height: 6px;
  margin: 2px;
  border: none;
  border-radius: 9999px;
  background-color: @wos_thumb;
  background-clip: padding-box;
3|  transition: all 120ms ease-out;
}

scrollbar slider:hover { background-color: @wos_thumb; }
scrollbar slider:active { background-color: @wos_thumb_pressed; }
scrollbar.vertical slider { min-height: 40px; }
scrollbar.horizontal slider { min-width: 40px; }
scrollbar:disabled slider { background-color: transparent; }

scrollbar.overlay-indicator:not(.dragging):not(.hovering) { opacity: 0.85; }
scrollbar.overlay-indicator:not(.dragging):not(.hovering) slider { min-width: 3px; min-height: 3px; margin: 3px; }
scrollbar.overlay-indicator:not(.dragging):not(.hovering).vertical slider { min-height: 40px; }
scrollbar.overlay-indicator:not(.dragging):not(.hovering).horizontal slider { min-width: 40px; }
scrollbar.overlay-indicator.dragging, scrollbar.overlay-indicator.hovering { background-color: transparent; }

scrolledwindow viewport.frame, scrolledwindow.frame { border: 1px solid @wos_border_field; border-radius: 8px; }
3|scrolledwindow overshoot.top, scrolledwindow overshoot.bottom, scrolledwindow overshoot.left, scrolledwindow overshoot.right { background: none; }
3|scrolledwindow undershoot.top, scrolledwindow undershoot.bottom, scrolledwindow undershoot.left, scrolledwindow undershoot.right { background: none; }
3|scrolledwindow junction { background-color: transparent; border: none; }
4|scrolledwindow > overshoot.top, scrolledwindow > overshoot.bottom, scrolledwindow > overshoot.left, scrolledwindow > overshoot.right { background: none; box-shadow: none; }
4|scrolledwindow > undershoot.top, scrolledwindow > undershoot.bottom, scrolledwindow > undershoot.left, scrolledwindow > undershoot.right { background: none; box-shadow: none; }

/* Frames, separators and panes */

frame > border, .frame { border: 1px solid @wos_border_field; border-radius: 8px; }
frame.flat > border, .frame.flat { border-style: none; }
3|frame > label { margin: 0 4px; }
separator { min-width: 1px; min-height: 1px; background-color: @wos_divider; }
separator.spacer { background: none; }
3|paned > separator { min-width: 1px; min-height: 1px; -gtk-icon-source: none; border-style: none; background-color: @wos_divider; background-image: none; }
3|paned.horizontal > separator { margin: 0 -4px; padding: 0 4px; background-clip: content-box; }
3|paned.vertical > separator { margin: -4px 0; padding: 4px 0; background-clip: content-box; }
4|paned > separator { min-width: 1px; min-height: 1px; background-color: @wos_divider; background-clip: content-box; }
4|paned.horizontal > separator { margin: 0 -4px; padding: 0 4px; }
4|paned.vertical > separator { margin: -4px 0; padding: 4px 0; }
paned > separator.wide { min-width: 5px; min-height: 5px; background-color: @theme_bg_color_breeze; }

expander title > arrow, expander > arrow, expander-widget > box > title > expander,
treeview.view expander, row expander { min-width: 16px; min-height: 16px; color: @wos_muted; -gtk-icon-source: -gtk-recolor(url("../assets/pan-end-symbolic.svg")); }
expander title > arrow:dir(rtl), expander > arrow:dir(rtl), treeview.view expander:dir(rtl) { -gtk-icon-source: -gtk-recolor(url("../assets/pan-start-symbolic.svg")); }
expander title > arrow:checked, expander > arrow:checked, expander-widget > box > title > expander:checked,
treeview.view expander:checked, row expander:checked { -gtk-icon-source: -gtk-recolor(url("../assets/pan-down-symbolic.svg")); }
expander title > arrow:hover, expander > arrow:hover, treeview.view expander:hover { color: @theme_fg_color_breeze; }

/* Lists and trees */

list, listview, columnview, treeview.view { color: @theme_text_color_breeze; background-color: @theme_base_color_breeze; border-color: @wos_divider; }
list.content, list.boxed-list, .boxed-list { border: 1px solid @wos_border_field; border-radius: 10px; background-color: @wos_card; }
row { border-radius: 0; }
row.activatable:hover, listview > row:hover, columnview > listview > row:hover { background-color: @wos_selected; }
row.activatable:active { background-color: @wos_pressed; }
row:selected, listview > row:selected, columnview > listview > row:selected { color: @theme_text_color_breeze; background-color: @wos_row_selected; }
row:selected:hover { background-color: @wos_row_selected_hover; }
row:selected label, row:selected image { color: @theme_text_color_breeze; }
row:disabled { color: @wos_disabled; }

treeview.view { -GtkTreeView-grid-line-width: 1; -GtkTreeView-grid-line-pattern: ''; -GtkTreeView-tree-line-width: 1; -GtkTreeView-tree-line-pattern: ''; -GtkTreeView-expander-size: 16; -GtkTreeView-horizontal-separator: 4; border-left-color: @wos_divider; border-top-color: @wos_divider; }
treeview.view:hover { background-color: @wos_selected; }
treeview.view:selected, treeview.view:selected:focus { color: @theme_text_color_breeze; background-color: @wos_row_selected; }
treeview.view:disabled { color: @wos_disabled; }
treeview.view.separator { min-height: 5px; color: @wos_divider; }
treeview.view:drop(active) { border-style: solid none; border-width: 1px; border-color: @theme_selected_bg_color_breeze; }
treeview.view.progressbar, treeview.view.progressbar:selected { border-radius: 2px; background-color: @theme_selected_bg_color_breeze; background-image: none; color: @theme_selected_fg_color_breeze; }
treeview.view.trough { border-radius: 2px; background-color: @wos_progress_track; }

treeview.view header button, columnview > header > button, columnview row.header {
  min-height: 20px;
  padding: 5px 10px;
  border-width: 0 1px 1px 0;
  border-style: solid;
  border-color: @wos_divider;
  border-radius: 0;
  color: @wos_muted;
  background-color: @theme_base_color_breeze;
  font-weight: 400;
}

treeview.view header button:hover, columnview > header > button:hover { color: @theme_fg_color_breeze; background-color: @wos_selected; }
treeview.view header button:active, columnview > header > button:active { background-color: @wos_pressed; }
treeview.view header button:last-child, columnview > header > button:last-child { border-right-style: none; }
3|treeview.view header button sort-indicator, treeview.view header button arrow { min-width: 12px; min-height: 12px; color: @wos_muted; }
4|columnview > header > button sort-indicator { min-width: 12px; min-height: 12px; color: @wos_muted; }

/* Side columns and the file chooser */

.sidebar, placessidebar, stacksidebar, .navigation-sidebar {
  border-style: none;
  background-color: transparent;
}

placessidebar list, stacksidebar list, .sidebar list, .navigation-sidebar, placessidebar > viewport, placessidebar > scrolledwindow {
  background-color: transparent;
}

.sidebar:not(separator):dir(ltr), .sidebar.left, placessidebar:dir(ltr) { border-right: 1px solid @wos_divider; border-left-style: none; }
.sidebar:not(separator):dir(rtl), .sidebar.right, placessidebar:dir(rtl) { border-left: 1px solid @wos_divider; border-right-style: none; }
placessidebar.frame, .sidebar.frame { border-width: 0 1px 0 0; border-style: solid; border-color: @wos_divider; border-radius: 0; }
placessidebar.frame:dir(rtl), .sidebar.frame:dir(rtl) { border-width: 0 0 0 1px; }

placessidebar row, stacksidebar row, .sidebar row, .navigation-sidebar > row {
  min-height: 32px;
  margin: 1px 6px;
  padding: 0 8px;
  border-radius: 6px;
  color: @theme_fg_color_breeze;
}

placessidebar row:hover, stacksidebar row:hover, .sidebar row:hover, .navigation-sidebar > row:hover { background-color: @wos_selected; }

placessidebar row:selected, stacksidebar row:selected, .sidebar row:selected, .navigation-sidebar > row:selected {
  color: @theme_fg_color_breeze;
  background-color: @wos_selected;
  box-shadow: inset 3px 0 @theme_selected_bg_color_breeze;
}

placessidebar row:selected:dir(rtl), .sidebar row:selected:dir(rtl) { box-shadow: inset -3px 0 @theme_selected_bg_color_breeze; }
placessidebar row image.sidebar-icon { color: @wos_muted; margin-right: 10px; }
placessidebar row image.sidebar-icon:dir(rtl) { margin-left: 10px; margin-right: 0; }
placessidebar row.sidebar-placeholder-row { border: 1px dashed @wos_border_control; background-color: transparent; }
placessidebar row.sidebar-new-bookmark-row { color: @wos_accent_text; }
placessidebar row:drop(active) { box-shadow: inset 0 0 0 1px @theme_selected_bg_color_breeze; }
placessidebar separator, .sidebar separator { margin: 4px 12px; }

filechooser { background-color: @theme_bg_color_breeze; }
filechooser .path-bar button, pathbar > button { padding: 5px 10px; border-color: transparent; background-color: transparent; }
filechooser .path-bar button:hover, pathbar > button:hover { background-color: @wos_hover; }
filechooser .path-bar button:checked, pathbar > button:checked { color: @theme_fg_color_breeze; background-color: @wos_selected; font-weight: 600; }
filechooser #pathbarbox, filechooser .search-bar { border-bottom: 1px solid @wos_divider; padding: 6px; }
filechooser actionbar { border-top: 1px solid @wos_divider; }
filechooser placesview row { min-height: 32px; }
3|filechooser .dialog-action-box { border-top: 1px solid @wos_divider; }
filechooser treeview.view, filechooser columnview { background-color: @theme_base_color_breeze; }
3|filechooser paned > separator { background-color: @wos_divider; }

/* Notebooks: the current tab joins its page, as the Loomra OS title-bar tabs do */

notebook { padding: 0; }
notebook > stack:not(:only-child) { background-color: @theme_bg_color_breeze; }
notebook.frame { border: 1px solid @wos_border_field; border-radius: 8px; }
notebook > header { padding: 4px 4px 0; border: none; background-color: transparent; box-shadow: inset 0 -1px @wos_divider; }
notebook > header.bottom { padding: 0 4px 4px; box-shadow: inset 0 1px @wos_divider; }
notebook > header.left { padding: 4px 0 4px 4px; box-shadow: inset -1px 0 @wos_divider; }
notebook > header.right { padding: 4px 4px 4px 0; box-shadow: inset 1px 0 @wos_divider; }
notebook > header > tabs > tab { min-height: 20px; min-width: 20px; padding: 7px 14px; border: none; color: @wos_muted; background-color: transparent; }
notebook > header.top > tabs > tab { border-radius: 10px 10px 0 0; }
notebook > header.bottom > tabs > tab { border-radius: 0 0 10px 10px; }
notebook > header.left > tabs > tab { border-radius: 10px 0 0 10px; }
notebook > header.right > tabs > tab { border-radius: 0 10px 10px 0; }
notebook > header > tabs > tab:hover { color: @theme_fg_color_breeze; background-color: @wos_soft; }
notebook > header > tabs > tab:checked { color: @theme_fg_color_breeze; background-color: @wos_tab; }
notebook > header > tabs > tab:checked:hover { background-color: @wos_tab; }
3|notebook > header > tabs > tab label { padding: 0; }
notebook > header > tabs > tab button.flat { min-width: 16px; min-height: 16px; margin: -4px -6px -4px 6px; padding: 2px; border-radius: 4px; color: @wos_muted; }
notebook > header > tabs > tab button.flat:hover { color: @theme_fg_color_breeze; background-color: @wos_hover; }
notebook > header > tabs > arrow { min-width: 16px; min-height: 16px; padding: 4px; border-radius: 6px; color: @wos_muted; }
notebook > header > tabs > arrow:hover { background-color: @wos_hover; color: @theme_fg_color_breeze; }
notebook > header > tabs > arrow.up { -gtk-icon-source: -gtk-recolor(url("../assets/pan-end-symbolic.svg")); }
notebook > header > tabs > arrow.down { -gtk-icon-source: -gtk-recolor(url("../assets/pan-start-symbolic.svg")); }

/* Menus, popovers and tooltips: the menu glass with 14px corners and 34px rows */

3|menubar, .menubar { padding: 0 4px; -GtkWidget-window-dragging: true; background-color: transparent; box-shadow: none; }
3|menubar > menuitem, .menubar > menuitem { min-height: 18px; padding: 6px 10px; border-radius: 6px; }
3|menubar > menuitem:hover, .menubar > menuitem:hover { background-color: @wos_hover; }
3|menubar > menuitem:disabled { color: @wos_disabled; }
4|popovermenubar { padding: 0 4px; }
4|popovermenubar > item { min-height: 18px; padding: 6px 10px; border-radius: 6px; }
4|popovermenubar > item:selected { background-color: @wos_hover; }

3|menu, .menu, .context-menu {
3|  margin: 4px;
3|  padding: 6px;
3|  border: none;
3|  border-radius: 14px;
3|  color: @theme_fg_color_breeze;
3|  background-color: @wos_menu;
3|  font: initial;
3|}

3|.csd menu, .csd .menu, .csd .context-menu { border: none; }
3|menu menuitem { min-height: 18px; min-width: 40px; padding: 8px 12px; border-radius: 7px; text-shadow: none; }
3|menu menuitem:hover { background-color: @wos_selected; }
3|menu menuitem:active { background-color: @wos_pressed; }
3|menu menuitem:disabled { color: @wos_disabled; }
3|menu menuitem accelerator { color: @wos_placeholder; margin-left: 24px; }
3|menu menuitem arrow { min-width: 16px; min-height: 16px; color: @wos_muted; }
3|menu menuitem arrow:dir(ltr) { -gtk-icon-source: -gtk-recolor(url("../assets/pan-end-symbolic.svg")); margin-left: 10px; }
3|menu menuitem arrow:dir(rtl) { -gtk-icon-source: -gtk-recolor(url("../assets/pan-start-symbolic.svg")); margin-right: 10px; }
3|menu > arrow { min-width: 16px; min-height: 16px; padding: 4px; border-radius: 7px; background-color: @wos_menu; }
3|menu > arrow.top { -gtk-icon-source: -gtk-recolor(url("../assets/pan-up-symbolic.svg")); }
3|menu > arrow.bottom { -gtk-icon-source: -gtk-recolor(url("../assets/pan-down-symbolic.svg")); }
3|menu separator, .menu separator { margin: 4px 0; }
3|menuitem image { margin-right: 4px; }

3|.csd.popup decoration, window.popup decoration { border-radius: 14px; box-shadow: 0 8px 22px @wos_shadow_menu, 0 0 0 1px @wos_border_menu; }
3|window.popup { background-color: transparent; }
3|.csd.popup, .popup { border-radius: 14px; }

popover.background, popover.menu {
3|  padding: 6px;
3|  border: 1px solid @wos_border_menu;
3|  border-radius: 14px;
3|  background-color: @wos_menu;
3|  box-shadow: 0 6px 18px @wos_shadow_menu;
  color: @theme_fg_color_breeze;
  font: initial;
}

4|popover > contents { padding: 6px; border: 1px solid @wos_border_menu; border-radius: 14px; background-color: @wos_menu; box-shadow: 0 6px 18px @wos_shadow_menu; }
4|popover > arrow { border: 1px solid @wos_border_menu; background-color: @wos_menu; }
4|popover.menu > contents { padding: 6px; }
3|popover.background > list, popover.background > .view, popover.background > toolbar { border-style: none; background-color: transparent; }
4|popover > contents > list, popover > contents > .view, popover > contents > listview { border-style: none; background-color: transparent; }
popover separator { margin: 4px 0; }
popover list row { border-radius: 7px; }

modelbutton.flat, popover.menu modelbutton, popover.menu menuitem, .menuitem.button.flat {
  min-height: 18px;
  min-width: 40px;
  padding: 8px 12px;
  border: none;
  border-radius: 7px;
  color: @theme_fg_color_breeze;
  background-color: transparent;
}

modelbutton.flat:hover, popover.menu modelbutton:hover, .menuitem.button.flat:hover, popover.menu modelbutton:selected { background-color: @wos_selected; }
modelbutton.flat:active, popover.menu modelbutton:active { background-color: @wos_pressed; }
modelbutton.flat:disabled, popover.menu modelbutton:disabled { color: @wos_disabled; }
modelbutton.flat arrow, popover.menu modelbutton arrow { min-width: 16px; min-height: 16px; color: @wos_muted; }
modelbutton.flat arrow.right, popover.menu modelbutton arrow.right { -gtk-icon-source: -gtk-recolor(url("../assets/pan-end-symbolic.svg")); }
modelbutton.flat arrow.left, popover.menu modelbutton arrow.left { -gtk-icon-source: -gtk-recolor(url("../assets/pan-start-symbolic.svg")); }
4|popover.menu modelbutton accelerator { color: @wos_placeholder; margin-left: 24px; }

tooltip {
  padding: 6px 10px;
  border-radius: 6px;
  box-shadow: none;
  text-shadow: none;
  color: @theme_fg_color_breeze;
3|  -gtk-icon-shadow: none;
}

tooltip.background { background-color: @wos_menu; background-clip: padding-box; border: 1px solid @wos_border_menu; }
3|tooltip decoration { background-color: transparent; }
tooltip * { padding: 0; background-color: transparent; color: inherit; }
3|.csd tooltip.background { border-radius: 6px; }

/* Toolbars, action bars, info bars and the rest */

toolbar, .toolbar, .inline-toolbar, searchbar > revealer > box, .search-bar, actionbar > revealer > box {
  padding: 4px;
  border: none;
  background-color: transparent;
3|  -GtkWidget-window-dragging: true;
}

toolbar separator, .toolbar separator { min-width: 1px; margin: 6px 4px; }
.inline-toolbar { border-top: 1px solid @wos_divider; }
searchbar > revealer > box, .search-bar { border-bottom: 1px solid @wos_divider; }
actionbar > revealer > box { border-top: 1px solid @wos_divider; }

infobar { border: none; }
3|infobar.info, infobar.question, infobar.warning, infobar.error { border-radius: 0; }
3|infobar.info, infobar.question { color: @theme_fg_color_breeze; background-color: @wos_card; box-shadow: inset 0 -1px @wos_divider; }
3|infobar.warning { color: @theme_fg_color_breeze; background-color: @wos_warning_soft; box-shadow: inset 3px 0 @wos_warning; }
3|infobar.error { color: @theme_fg_color_breeze; background-color: @wos_danger_soft; box-shadow: inset 3px 0 @wos_danger; }
4|infobar.info > revealer > box, infobar.question > revealer > box { color: @theme_fg_color_breeze; background-color: @wos_card; box-shadow: inset 0 -1px @wos_divider; }
4|infobar.warning > revealer > box { color: @theme_fg_color_breeze; background-color: @wos_warning_soft; box-shadow: inset 3px 0 @wos_warning; }
4|infobar.error > revealer > box { color: @theme_fg_color_breeze; background-color: @wos_danger_soft; box-shadow: inset 3px 0 @wos_danger; }
infobar button { min-height: 16px; padding: 5px 12px; }
4|infobar > revealer > box { padding: 8px 12px; border-spacing: 12px; }

.app-notification, .app-notification.frame {
  margin: 8px;
  padding: 10px 14px;
  border: 1px solid @wos_border_menu;
  border-radius: 10px;
  color: @theme_fg_color_breeze;
  background-color: @wos_menu;
  box-shadow: 0 6px 18px @wos_shadow_menu;
}

.osd, .osd.background, overlay > revealer > box.osd {
  border-radius: 10px;
  color: @theme_fg_color_breeze;
  background-color: @wos_menu;
}

calendar { padding: 4px; border: 1px solid @wos_border_field; border-radius: 8px; color: @theme_text_color_breeze; background-color: @wos_field; }
calendar:selected, calendar > grid > label.day-number:selected { border-radius: 9999px; color: @theme_selected_fg_color_breeze; background-color: @theme_selected_bg_color_breeze; }
calendar.header, calendar > header { border-bottom: 1px solid @wos_divider; border-radius: 0; }
calendar.highlight, calendar > grid > label.day-name { color: @wos_muted; font-size: smaller; }
calendar:indeterminate, calendar > grid > label.day-number.other-month { color: @wos_placeholder; }
calendar.button, calendar > header > button { border-color: transparent; background-color: transparent; }
calendar.button:hover, calendar > header > button:hover { background-color: @wos_hover; }

colorswatch { border-radius: 6px; }
colorswatch.light overlay, colorswatch.dark overlay { box-shadow: inset 0 0 0 1px @wos_border_control; border-radius: 6px; }
colorswatch:selected overlay { box-shadow: inset 0 0 0 2px @theme_selected_bg_color_breeze, inset 0 0 0 3px @theme_bg_color_breeze; }
colorswatch#add-color-button { color: @theme_fg_color_breeze; background-color: @wos_control; }

/* Dialogs */

3|messagedialog .titlebar { min-height: 20px; border-style: none; background-color: transparent; box-shadow: none; }
3|messagedialog .dialog-action-area button { min-height: 20px; padding: 7px 14px; }
3|messagedialog.csd .dialog-action-area button { border-radius: 8px; }
3|dialog .dialog-action-box, messagedialog .dialog-action-box { margin: 0; padding: 16px; border-top: none; background-color: @wos_card; }
4|window.dialog.message .dialog-action-area { padding: 16px; border-spacing: 8px; background-color: @wos_card; }
4|window.dialog.message .dialog-action-area > button { border-radius: 8px; }
messagedialog .message-area, window.dialog.message .message-area { padding: 24px 24px 16px; }
messagedialog .titlebar label.title { font-weight: 600; }

/* Title bars and the window buttons (wildos-branding aurorae, WindowButton).
   Like KWin's title bar, a header bar is the window colour with no line
   below it, so the bar and the app read as one sheet. */

headerbar, .titlebar:not(headerbar) {
  min-height: 42px;
  padding: 0 0 0 12px;
  border: none;
  border-radius: 0;
  color: @theme_titlebar_foreground_breeze;
  background-color: @theme_bg_color_breeze;
  background-image: none;
  box-shadow: none;
}

3|headerbar { -GtkWidget-window-dragging: true; }
headerbar:backdrop, .titlebar:backdrop { color: @theme_titlebar_foreground_backdrop_breeze; }
headerbar .title, .titlebar .title { padding: 0 12px; font-weight: 600; }
headerbar .subtitle, .titlebar .subtitle { font-size: smaller; color: @wos_muted; }
headerbar:backdrop .title, headerbar:backdrop .subtitle { color: @theme_titlebar_foreground_backdrop_breeze; }
.titlebar:not(headerbar) > separator, headerbar separator.titlebutton, headerbar > windowhandle > box > separator { background-color: transparent; }
headerbar.flat, headerbar.default-decoration, .titlebar.flat { box-shadow: none; }
headerbar.selection-mode { color: @theme_selected_fg_color_breeze; background-color: @theme_selected_bg_color_breeze; }

headerbar entry, headerbar spinbutton, headerbar separator:not(.sidebar), headerbar button:not(.titlebutton),
.titlebar entry, .titlebar button:not(.titlebutton) { margin-top: 5px; margin-bottom: 5px; }

headerbar button:not(.titlebutton):not(.suggested-action):not(.destructive-action):not(:checked),
.titlebar button:not(.titlebutton):not(.suggested-action):not(.destructive-action):not(:checked) {
  border-color: transparent;
  background-color: transparent;
}

headerbar button:not(.titlebutton):hover, .titlebar button:not(.titlebutton):hover { background-color: @wos_hover; }
headerbar button:not(.titlebutton):active, .titlebar button:not(.titlebutton):active { background-color: @wos_pressed; }
headerbar button:not(.titlebutton):checked, .titlebar button:not(.titlebutton):checked { color: @theme_fg_color_breeze; background-color: @wos_selected; border-color: transparent; }
headerbar .linked > button:not(.titlebutton) { border-radius: 8px; }
headerbar stackswitcher > button:checked, headerbar .stack-switcher > button:checked { background-color: @wos_selected; }

/* 46 by 42 like KWin's buttons, flush with the top right corner. The glyphs
   are the icon theme's window-*-symbolic, drawn in the button's colour, which
   is also where Chromium on its GTK look takes them from. GTK and Chromium
   put 6px between the buttons, which the margin takes back. */
3|headerbar button.titlebutton, .titlebar button.titlebutton,
windowcontrols > button, headerbar.default-decoration windowcontrols > button {
  min-width: 46px;
  min-height: 42px;
  margin: 0 0 0 -6px;
  padding: 0;
  border: none;
  border-radius: 0;
  color: @theme_titlebar_foreground_breeze;
  background-color: transparent;
  background-image: none;
  box-shadow: none;
  text-shadow: none;
3|  -gtk-icon-shadow: none;
3|  transition: background-color 150ms ease-out;
}

4|windowcontrols { border-spacing: 0; margin: 0; }
4|windowcontrols > button > image { padding: 0; background: none; box-shadow: none; -gtk-icon-size: 16px; }
3|headerbar button.titlebutton:first-child, .titlebar button.titlebutton:first-child { margin-left: 0; }
/* Chromium lays out each button on its own (each is a first child), always
   6px apart. It places them from the window's edge inwards and takes the
   outermost one's left margin as its gap from that edge, so close keeps no
   margin or it would stick out of the window. */
3|headerbar windowcontrols button.titlebutton, headerbar windowcontrols button.titlebutton:first-child { margin-left: -6px; }
3|headerbar windowcontrols button.titlebutton.close, headerbar windowcontrols button.titlebutton.close:first-child { margin-left: 0; }
4|windowcontrols > button:first-child { margin-left: 0; }

3|headerbar button.titlebutton:hover, .titlebar button.titlebutton:hover,
windowcontrols > button:hover { background-color: @wos_title_hover; }
3|headerbar button.titlebutton:active, .titlebar button.titlebutton:active,
windowcontrols > button:active { background-color: @wos_title_pressed; color: alpha(@theme_titlebar_foreground_breeze, 0.8); }
3|headerbar button.titlebutton:backdrop, .titlebar button.titlebutton:backdrop,
windowcontrols > button:backdrop { color: alpha(@theme_titlebar_foreground_breeze, 0.55); }
3|headerbar button.titlebutton:disabled, .titlebar button.titlebutton:disabled,
windowcontrols > button:disabled { color: alpha(@theme_titlebar_foreground_breeze, 0.3); }

3|headerbar button.titlebutton.close:hover, .titlebar button.titlebutton.close:hover,
windowcontrols > button.close:hover { color: #ffffff; background-color: #c4463f; }
3|headerbar button.titlebutton.close:active, .titlebar button.titlebutton.close:active,
windowcontrols > button.close:active { color: rgba(255, 255, 255, 0.9); background-color: #a63a34; }

/* The red meets the window's rounded corner unless the window fills the
   screen. Chromium's buttons have no siblings, so its close button is matched
   without :last-child. */
3|window:not(.maximized):not(.fullscreen):not(.tiled):not(.tiled-top):not(.tiled-right) headerbar button.titlebutton.close:last-child,
3|window:not(.maximized):not(.fullscreen):not(.tiled):not(.tiled-top):not(.tiled-right) .titlebar button.titlebutton.close:last-child,
3|window:not(.maximized):not(.fullscreen):not(.tiled):not(.tiled-top):not(.tiled-right) headerbar windowcontrols button.titlebutton.close { border-top-right-radius: 14px; }
4|window:not(.maximized):not(.fullscreen):not(.tiled):not(.tiled-top):not(.tiled-right) windowcontrols.end > button.close:last-child { border-top-right-radius: 14px; }

/* Client-side windows: 14px corners, the 1px glass edge and the window shadow */

window.csd, window.solid-csd { border-radius: 14px; }
3|window.csd > .titlebar, window.csd > headerbar { border-radius: 14px 14px 0 0; }
4|window.csd > .titlebar, window.csd > headerbar, window.csd > headerbar > windowhandle { border-radius: 14px 14px 0 0; }

decoration {
  border-radius: 14px;
  box-shadow: 0 8px 28px @wos_shadow, 0 0 0 1px @wos_window_edge;
3|  margin: 10px;
}

decoration:backdrop { box-shadow: 0 4px 16px alpha(@wos_shadow, 0.6), 0 0 0 1px @wos_window_edge; }

window.maximized, window.fullscreen, window.tiled, window.tiled-top, window.tiled-left, window.tiled-right, window.tiled-bottom,
window.maximized > .titlebar, window.fullscreen > .titlebar, window.tiled > .titlebar,
window.maximized > headerbar, window.fullscreen > headerbar, window.tiled > headerbar,
.maximized decoration, .fullscreen decoration, .tiled decoration, .tiled-top decoration, .tiled-left decoration, .tiled-right decoration, .tiled-bottom decoration {
  border-radius: 0;
}

.maximized decoration, .fullscreen decoration { box-shadow: none; }
.tiled decoration, .tiled-top decoration, .tiled-left decoration, .tiled-right decoration, .tiled-bottom decoration { box-shadow: 0 0 0 1px @wos_window_edge; }
.solid-csd decoration { margin: 0; padding: 4px; box-shadow: inset 0 0 0 4px @theme_bg_color_breeze, inset 0 0 0 5px @wos_window_edge; border-radius: 0; }
.ssd decoration { box-shadow: none; }
.ssd .titlebar, .ssd headerbar, .ssd headerbar.titlebar { border-radius: 0; }
"""


def render(gtk4, dark):
    out = []
    for line in CSS.strip("\n").split("\n"):
        if line.startswith("3|"):
            if gtk4:
                continue
            line = line[2:]
        elif line.startswith("4|"):
            if not gtk4:
                continue
            line = line[2:]
        out.append(line)
    body = "\n".join(out)
    if gtk4:
        # GTK 4 dropped these GTK 3 extensions and warns on each.
        body = re.sub(r"^\s*-Gtk[A-Za-z]+-[a-z-]+:[^;]*;\s*", "", body, flags=re.M)
        body = re.sub(r"-GtkTreeView-[a-z-]+: [^;]*; ", "", body)
        body = body.replace("font: initial;", "")
    else:
        body = body.replace(":focus-visible", ":focus").replace(":focus-within", ":focus")
    return header(dark) + "\n" + body + "\n"


def main():
    tool = icon_tool()
    for name, body in GLYPHS.items():
        svg = tool.symbolic_svg(body, 16, 2)
        tool.write_text(OUT / "assets" / f"{name}-symbolic.svg", svg)
    for gtk4, folder in ((False, "gtk-3.0"), (True, "gtk-4.0")):
        for dark, fname in ((False, "gtk.css"), (True, "gtk-dark.css")):
            tool.write_text(OUT / folder / fname, render(gtk4, dark))
    tool.write_text(OUT / "index.theme", (
        "[Desktop Entry]\n"
        "Type=X-GNOME-Metatheme\n"
        "Name=Loomra OS\n"
        "Comment=Loomra OS controls and window buttons for GTK apps\n"
        "Encoding=UTF-8\n"
        "\n"
        "[X-GNOME-Metatheme]\n"
        "GtkTheme=WildOS\n"
        "IconTheme=WildOS\n"
        "CursorTheme=Breeze_Light\n"
    ))


if __name__ == "__main__":
    main()
