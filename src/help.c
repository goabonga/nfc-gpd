/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "help.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const nfc_gpd_config *bound;
static nfc_gpd_config defaults;
static ctui_help_entry general[3];
static ctui_help_entry tags[5];
static const ctui_help_group groups[] = {
    {"General", general, COUNT(general)},
    {"Tags", tags, COUNT(tags)},
};

/* The bound configuration, or the defaults. */
static const nfc_gpd_config *config(void)
{
	if (bound)
		return bound;
	if (!defaults.bindings[NFC_GPD_ACT_QUIT].count)
		nfc_gpd_config_default(&defaults);
	return &defaults;
}

void nfc_gpd_help_bind(const nfc_gpd_config *c)
{
	bound = c;
}

void nfc_gpd_help_open(nfc_gpd_help *help)
{
	const nfc_gpd_config *c = config();

	general[0] = (ctui_help_entry){c->bindings[NFC_GPD_ACT_HELP].label,
				       "Show the keyboard shortcuts"};
	general[1] = (ctui_help_entry){"Esc", "Close the shortcuts"};
	general[2] =
	    (ctui_help_entry){c->bindings[NFC_GPD_ACT_QUIT].label, "Quit"};
	tags[0] = (ctui_help_entry){"Up / Down", "Select a tag"};
	tags[1] = (ctui_help_entry){c->bindings[NFC_GPD_ACT_DETAIL].label,
				    "Show the selected tag, or go back"};
	tags[2] = (ctui_help_entry){c->bindings[NFC_GPD_ACT_MEMORY].label,
				    "Show the memory, or the rest"};
	tags[3] = (ctui_help_entry){"Esc", "Go back to the tags"};
	tags[4] = (ctui_help_entry){c->bindings[NFC_GPD_ACT_FORGET].label,
				    "Forget the tags that left"};
	ctui_helpview_init(&help->view, groups, COUNT(groups));
	help->view.title = "Keyboard shortcuts";
	help->open = true;
}

void nfc_gpd_help_key(nfc_gpd_help *help, int key, int lines, int cols)
{
	if (!help->open)
		return;
	if (nfc_gpd_config_action(config(), key) == NFC_GPD_ACT_HELP ||
	    ctui_helpview_key(&help->view, key, lines, cols) !=
		CTUI_DIALOG_OPEN)
		help->open = false;
}

void nfc_gpd_help_mouse(nfc_gpd_help *help, int y, int x, mmask_t bstate,
			int lines, int cols)
{
	if (!help->open)
		return;
	if (bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) {
		if (ctui_helpview_click(&help->view, lines, cols, y, x) !=
		    CTUI_DIALOG_OPEN)
			help->open = false;
	} else if (bstate & BUTTON4_PRESSED) {
		ctui_helpview_wheel(&help->view, lines, cols, -1);
	} else if (bstate & BUTTON5_PRESSED) {
		ctui_helpview_wheel(&help->view, lines, cols, 1);
	}
}

void nfc_gpd_help_draw(const nfc_gpd_help *help)
{
	if (help->open)
		ctui_helpview_draw(&help->view);
}
