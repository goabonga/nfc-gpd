/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "nfc-gpd.h"

#include <stdio.h>

int main(int argc, char **argv)
{
	int status = nfc_gpd_cli(argc, argv, stdout, stderr);

	return status < 0 ? nfc_gpd_run() : status;
}
