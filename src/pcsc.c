/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "pcsc.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winscard.h>

/* Whether a reader state has a flag; the flags of PC/SC are signed. */
#define HAS(event, flag) (((event) & (DWORD)(flag)) != 0)

struct pcsc {
	SCARDCONTEXT context;
	bool established;
	/* The card being talked to. */
	SCARDHANDLE card;
	DWORD protocol;
	bool connected;
};

/* Leaves the service, which will be looked for again. */
static void leave(struct pcsc *pcsc)
{
	if (pcsc->established)
		SCardReleaseContext(pcsc->context);
	pcsc->established = false;
	pcsc->connected = false;
}

static void service_down(struct pcsc *pcsc, struct nfc_gpd_scan *out, LONG why)
{
	snprintf(out->service, sizeof(out->service),
		 "the PC/SC service (pcscd) does not answer: %s",
		 pcsc_stringify_error(why));
	out->count = 0;
	leave(pcsc);
}

/* The names of the readers, each ended by a NUL and the last by two; NULL
 * when there is none. The caller frees them. */
static char *list_readers(struct pcsc *pcsc, LONG *status)
{
	DWORD size = 0;
	char *names;

	*status = SCardListReaders(pcsc->context, NULL, NULL, &size);
	if (*status != SCARD_S_SUCCESS || size < 2)
		return NULL;
	names = calloc(size + 2, 1);
	if (!names)
		return NULL;
	*status = SCardListReaders(pcsc->context, NULL, names, &size);
	if (*status != SCARD_S_SUCCESS) {
		free(names);
		return NULL;
	}
	return names;
}

static void pcsc_scan(void *state, struct nfc_gpd_scan *out)
{
	struct pcsc *pcsc = state;
	SCARD_READERSTATE states[NFC_GPD_DEVICES_MAX];
	DWORD count = 0;
	char *names;
	LONG status;

	memset(out, 0, sizeof(*out));
	if (!pcsc->established) {
		status = SCardEstablishContext(SCARD_SCOPE_SYSTEM, NULL, NULL,
					       &pcsc->context);
		if (status != SCARD_S_SUCCESS) {
			service_down(pcsc, out, status);
			return;
		}
		pcsc->established = true;
	}
	names = list_readers(pcsc, &status);
	if (status != SCARD_S_SUCCESS &&
	    status != SCARD_E_NO_READERS_AVAILABLE) {
		service_down(pcsc, out, status);
		return;
	}
	memset(states, 0, sizeof(states));
	for (const char *name = names; name && *name;
	     name += strlen(name) + 1) {
		if (count == NFC_GPD_DEVICES_MAX)
			break;
		states[count].szReader = name;
		states[count].dwCurrentState = SCARD_STATE_UNAWARE;
		count++;
	}
	/* Asked what it does not know yet, the service answers at once. */
	if (count && SCardGetStatusChange(pcsc->context, 0, states, count) !=
			 SCARD_S_SUCCESS)
		count = 0; /* a reader went between the two questions */
	for (DWORD i = 0; i < count; i++) {
		struct nfc_gpd_seen *seen = &out->seen[out->count++];
		DWORD event = states[i].dwEventState;

		snprintf(seen->name, sizeof(seen->name), "%s",
			 states[i].szReader);
		seen->events = (uint32_t)(event >> 16U);
		if (HAS(event, SCARD_STATE_PRESENT) &&
		    !HAS(event, SCARD_STATE_MUTE) &&
		    states[i].cbAtr <= sizeof(seen->atr)) {
			seen->state = NFC_GPD_DEVICE_TAG;
			seen->atr_size = states[i].cbAtr;
			memcpy(seen->atr, states[i].rgbAtr, seen->atr_size);
		} else if (HAS(event, SCARD_STATE_EMPTY)) {
			seen->state = NFC_GPD_DEVICE_EMPTY;
		} else {
			seen->state = NFC_GPD_DEVICE_UNAVAILABLE;
		}
	}
	free(names);
}

/*
 * The card is taken for this daemon alone while it is read, so that a
 * card another program is using is never disturbed: that one is busy.
 */
static int pcsc_open(void *state, const char *reader)
{
	struct pcsc *pcsc = state;
	LONG status;

	if (!pcsc->established)
		return ENOTCONN;
	status =
	    SCardConnect(pcsc->context, reader, SCARD_SHARE_EXCLUSIVE,
			 (DWORD)SCARD_PROTOCOL_T0 | (DWORD)SCARD_PROTOCOL_T1,
			 &pcsc->card, &pcsc->protocol);
	if (status == SCARD_E_SHARING_VIOLATION)
		return EBUSY;
	if (status == SCARD_E_NO_SMARTCARD || status == SCARD_W_REMOVED_CARD)
		return ENODEV;
	if (status != SCARD_S_SUCCESS)
		return EIO;
	pcsc->connected = true;
	return 0;
}

static int pcsc_transmit(void *state, const uint8_t *command, size_t length,
			 uint8_t *answer, size_t *size)
{
	struct pcsc *pcsc = state;
	DWORD received = NFC_GPD_ANSWER_MAX;

	*size = 0;
	if (!pcsc->connected)
		return ENOTCONN;
	if (SCardTransmit(pcsc->card,
			  pcsc->protocol == SCARD_PROTOCOL_T0 ? SCARD_PCI_T0
							      : SCARD_PCI_T1,
			  command, (DWORD)length, NULL, answer,
			  &received) != SCARD_S_SUCCESS)
		return EIO;
	*size = received;
	return 0;
}

static void pcsc_close(void *state)
{
	struct pcsc *pcsc = state;

	if (pcsc->connected)
		SCardDisconnect(pcsc->card, SCARD_LEAVE_CARD);
	pcsc->connected = false;
}

static void pcsc_free(void *state)
{
	struct pcsc *pcsc = state;

	pcsc_close(pcsc);
	leave(pcsc);
	free(pcsc);
}

int nfc_gpd_pcsc_open(struct nfc_gpd_backend *backend)
{
	struct pcsc *pcsc = calloc(1, sizeof(*pcsc));

	if (!pcsc)
		return ENOMEM;
	backend->state = pcsc;
	backend->scan = pcsc_scan;
	backend->open = pcsc_open;
	backend->transmit = pcsc_transmit;
	backend->close = pcsc_close;
	backend->free = pcsc_free;
	return 0;
}
