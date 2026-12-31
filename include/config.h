/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_CONFIG_H
#define NFC_GPD_CONFIG_H

#include <ctui/theme.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#define NFC_GPD_BINDING_KEYS 4

typedef enum nfc_gpd_action {
	NFC_GPD_ACT_HELP,
	NFC_GPD_ACT_QUIT,
	NFC_GPD_ACT_DETAIL,
	NFC_GPD_ACT_MEMORY,
	NFC_GPD_ACT_FORGET,
	NFC_GPD_ACT_COUNT
} nfc_gpd_action;

typedef struct nfc_gpd_binding {
	int keys[NFC_GPD_BINDING_KEYS];
	size_t count;
	char label[128]; /* "F1 / ?", or "Disabled" */
} nfc_gpd_binding;

typedef struct nfc_gpd_config {
	nfc_gpd_binding bindings[NFC_GPD_ACT_COUNT];
	ctui_palette palette;
	ctui_style style;
	int foreground, background;
	char path[4096]; /* the file that was read, empty for the defaults */
} nfc_gpd_config;

void nfc_gpd_config_default(nfc_gpd_config *config);

/*
 * The defaults, overridden by $XDG_CONFIG_HOME/nfc-gpd/config.toml (or
 * ~/.config/nfc-gpd/config.toml) when it exists. False with a message in
 * error when the file cannot be read or is invalid.
 */
bool nfc_gpd_config_load(nfc_gpd_config *config, char *error, size_t cap);

/* The action bound to key, or NFC_GPD_ACT_COUNT. */
nfc_gpd_action nfc_gpd_config_action(const nfc_gpd_config *config, int key);

/* The key code of a shortcut name ("Ctrl+Q", "F1", "PageUp", "q"), or -1. */
int nfc_gpd_config_key(const char *name);

/* Installs the palette and the colours; call after newterm(). */
void nfc_gpd_config_apply(nfc_gpd_config *config);

/* Writes the default configuration as TOML. */
void nfc_gpd_config_dump(FILE *out);

#endif /* NFC_GPD_CONFIG_H */
