/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "config.h"
#include "nfc-gpd.h"

#include <stdlib.h>
#include <string.h>

static const char usage[] =
    "Usage: nfc [--ascii] [--no-color]\n"
    "       nfc --help | --version | --dump-config | --check-config\n";

static int check_config(FILE *out, FILE *err)
{
	nfc_gpd_config config;
	char error[512];

	if (!nfc_gpd_config_load(&config, error, sizeof(error))) {
		fprintf(err, "nfc: %s\n", error);
		return 1;
	}
	fprintf(out, "Configuration valid: %s\n",
		config.path[0] ? config.path : "defaults");
	return 0;
}

int nfc_gpd_cli(int argc, char **argv, FILE *out, FILE *err)
{
	int i = 1;

	/* ctui reads these two variables when the interface starts. */
	for (; i < argc; i++) {
		if (strcmp(argv[i], "--ascii") == 0)
			setenv("CTUI_ASCII", "1", 1);
		else if (strcmp(argv[i], "--no-color") == 0)
			setenv("NO_COLOR", "1", 1);
		else
			break;
	}
	if (i == argc)
		return -1;
	if (i == argc - 1 && strcmp(argv[i], "--version") == 0) {
		fputs(NFC_GPD_VERSION "\n", out);
		return 0;
	}
	if (i == argc - 1 &&
	    (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0)) {
		fputs(usage, out);
		fputs("\nA terminal application for NFC (near-field "
		      "communication).\n\n"
		      "  --ascii     draw with ASCII characters only\n"
		      "  --no-color  do not use colours (as NO_COLOR does)\n\n"
		      "Defaults: F1 or ? shows the shortcuts; q or Ctrl+Q "
		      "quits.\n",
		      out);
		return 0;
	}
	if (i == argc - 1 && strcmp(argv[i], "--dump-config") == 0) {
		nfc_gpd_config_dump(out);
		return 0;
	}
	if (i == argc - 1 && strcmp(argv[i], "--check-config") == 0)
		return check_config(out, err);
	fputs(usage, err);
	return 2;
}
