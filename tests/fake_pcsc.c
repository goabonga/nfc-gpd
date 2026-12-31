/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fake_pcsc.h"

#include <string.h>

struct fake_pcsc fake_pcsc;

const SCARD_IO_REQUEST g_rgSCardT0Pci = {SCARD_PROTOCOL_T0, 8};
const SCARD_IO_REQUEST g_rgSCardT1Pci = {SCARD_PROTOCOL_T1, 8};

#define CONTEXT 0x1234
#define CARD 0x5678

const char *pcsc_stringify_error(const LONG status)
{
	return status == SCARD_E_NO_SERVICE ? "Service not available."
					    : "Some other error.";
}

LONG SCardEstablishContext(DWORD scope, LPCVOID reserved1, LPCVOID reserved2,
			   LPSCARDCONTEXT context)
{
	(void)reserved1;
	(void)reserved2;
	if (scope != SCARD_SCOPE_SYSTEM)
		return SCARD_E_INVALID_VALUE;
	if (fake_pcsc.establish != SCARD_S_SUCCESS)
		return fake_pcsc.establish;
	fake_pcsc.contexts++;
	*context = CONTEXT;
	return SCARD_S_SUCCESS;
}

LONG SCardReleaseContext(SCARDCONTEXT context)
{
	if (context != CONTEXT || fake_pcsc.contexts <= 0)
		return SCARD_E_INVALID_HANDLE;
	fake_pcsc.contexts--;
	return SCARD_S_SUCCESS;
}

LONG SCardListReaders(SCARDCONTEXT context, LPCSTR groups, LPSTR readers,
		      LPDWORD size)
{
	DWORD needed = 1;

	(void)groups;
	if (context != CONTEXT || fake_pcsc.contexts <= 0)
		return SCARD_E_INVALID_HANDLE;
	if (fake_pcsc.list != SCARD_S_SUCCESS)
		return fake_pcsc.list;
	if (!fake_pcsc.count)
		return SCARD_E_NO_READERS_AVAILABLE;
	for (size_t i = 0; i < fake_pcsc.count; i++)
		needed += (DWORD)strlen(fake_pcsc.readers[i].name) + 1;
	if (readers) {
		char *at = readers;

		if (*size < needed)
			return SCARD_E_INSUFFICIENT_BUFFER;
		for (size_t i = 0; i < fake_pcsc.count; i++) {
			size_t length = strlen(fake_pcsc.readers[i].name) + 1;

			memcpy(at, fake_pcsc.readers[i].name, length);
			at += length;
		}
		*at = '\0';
	}
	*size = needed;
	return SCARD_S_SUCCESS;
}

static struct fake_reader *find(const char *name)
{
	for (size_t i = 0; i < fake_pcsc.count; i++)
		if (strcmp(fake_pcsc.readers[i].name, name) == 0)
			return &fake_pcsc.readers[i];
	return NULL;
}

LONG SCardGetStatusChange(SCARDCONTEXT context, DWORD timeout,
			  SCARD_READERSTATE *states, DWORD count)
{
	if (context != CONTEXT || fake_pcsc.contexts <= 0)
		return SCARD_E_INVALID_HANDLE;
	/* The daemon must never wait in here. */
	if (timeout != 0)
		return SCARD_E_INVALID_PARAMETER;
	if (fake_pcsc.status != SCARD_S_SUCCESS)
		return fake_pcsc.status;
	for (DWORD i = 0; i < count; i++) {
		const struct fake_reader *reader = find(states[i].szReader);

		if (!reader || states[i].dwCurrentState != SCARD_STATE_UNAWARE)
			return SCARD_E_UNKNOWN_READER;
		states[i].dwEventState = reader->state;
		states[i].cbAtr = reader->atr_size;
		memcpy(states[i].rgbAtr, reader->atr, reader->atr_size);
	}
	return SCARD_S_SUCCESS;
}

LONG SCardConnect(SCARDCONTEXT context, LPCSTR name, DWORD share,
		  DWORD protocols, LPSCARDHANDLE card, LPDWORD protocol)
{
	const struct fake_reader *reader = find(name);

	if (context != CONTEXT || fake_pcsc.contexts <= 0)
		return SCARD_E_INVALID_HANDLE;
	if (fake_pcsc.connect != SCARD_S_SUCCESS)
		return fake_pcsc.connect;
	if (!reader)
		return SCARD_E_UNKNOWN_READER;
	if (!(reader->state & (DWORD)SCARD_STATE_PRESENT))
		return SCARD_E_NO_SMARTCARD;
	if (reader->busy)
		return SCARD_E_SHARING_VIOLATION;
	if (!(protocols & (DWORD)SCARD_PROTOCOL_T1))
		return SCARD_E_PROTO_MISMATCH;
	fake_pcsc.cards++;
	fake_pcsc.share = share;
	strncpy(fake_pcsc.connected, name, sizeof(fake_pcsc.connected) - 1);
	*card = CARD;
	*protocol = SCARD_PROTOCOL_T1;
	return SCARD_S_SUCCESS;
}

LONG SCardDisconnect(SCARDHANDLE card, DWORD disposition)
{
	if (card != CARD || fake_pcsc.cards <= 0 ||
	    disposition != SCARD_LEAVE_CARD)
		return SCARD_E_INVALID_HANDLE;
	fake_pcsc.cards--;
	return SCARD_S_SUCCESS;
}

/* Every card echoes the command and says 90 00. */
LONG SCardTransmit(SCARDHANDLE card, const SCARD_IO_REQUEST *send_pci,
		   LPCBYTE command, DWORD length, SCARD_IO_REQUEST *receive_pci,
		   LPBYTE answer, LPDWORD size)
{
	(void)receive_pci;
	if (card != CARD || fake_pcsc.cards <= 0)
		return SCARD_E_INVALID_HANDLE;
	if (fake_pcsc.transmit != SCARD_S_SUCCESS)
		return fake_pcsc.transmit;
	if (length > sizeof(fake_pcsc.command) || *size < length + 2)
		return SCARD_E_INSUFFICIENT_BUFFER;
	fake_pcsc.pci = send_pci;
	memcpy(fake_pcsc.command, command, length);
	fake_pcsc.command_size = length;
	memcpy(answer, command, length);
	answer[length] = 0x90;
	answer[length + 1] = 0x00;
	*size = length + 2;
	return SCARD_S_SUCCESS;
}
