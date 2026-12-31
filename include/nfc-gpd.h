/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_H
#define NFC_GPD_H

#include <stdio.h>

#define NFC_GPD_VERSION "0.0.0"

/* Handles the command line; returns the exit status. */
int nfc_gpd_cli(int argc, char **argv, FILE *out, FILE *err);

#endif /* NFC_GPD_H */
