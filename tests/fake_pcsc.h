/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_TEST_FAKE_PCSC_H
#define NFC_GPD_TEST_FAKE_PCSC_H

#include <stdbool.h>
#include <stddef.h>
#include <winscard.h>

/*
 * A PC/SC service made of variables: fake_pcsc.c defines the functions of
 * libpcsclite that nfc-daemon calls, so that the tests link it in place of
 * the library and never reach a real pcscd.
 */
#define FAKE_READERS 20

struct fake_reader {
	const char *name;
	DWORD state; /* SCARD_STATE_*, with the count of events above */
	unsigned char atr[MAX_ATR_SIZE];
	DWORD atr_size;
	/* Whether another program is connected to its card. */
	bool busy;
};

struct fake_pcsc {
	/* What each function answers when it is not SCARD_S_SUCCESS. */
	LONG establish, list, status, connect, transmit;
	struct fake_reader readers[FAKE_READERS];
	size_t count;
	/* What is open, and what was asked. */
	int contexts, cards;
	DWORD share;
	char connected[MAX_READERNAME];
	unsigned char command[300];
	size_t command_size;
	const SCARD_IO_REQUEST *pci;
};

extern struct fake_pcsc fake_pcsc;

#endif /* NFC_GPD_TEST_FAKE_PCSC_H */
