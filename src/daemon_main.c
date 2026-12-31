/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon.h"
#include "feed.h"
#include "nfc-gpd.h"
#include "pcsc.h"
#include "server.h"
#include "session.h"
#include "socket.h"

#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define USAGE                                                                  \
	"Usage: nfc-daemon [--socket PATH] [--interval SECONDS]\n"             \
	"       nfc-daemon --help | --version\n"

#define MIN_INTERVAL 0.1
#define MAX_INTERVAL 60

static volatile sig_atomic_t stop;

static void on_signal(int number)
{
	(void)number;
	stop = 1;
}

static double monotonic(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static double realtime(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_REALTIME, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static bool parse_interval(const char *text, double *seconds)
{
	char *end;
	double value;

	errno = 0;
	value = strtod(text, &end);
	if (errno || end == text || *end || !isfinite(value) ||
	    value < MIN_INTERVAL || value > MAX_INTERVAL)
		return false;
	*seconds = value;
	return true;
}

/* Looks at the readers every interval seconds and answers the clients in
 * between. */
static int run(const char *socket, double interval,
	       const struct nfc_gpd_backend *backend)
{
	static struct nfc_gpd_session session;
	struct nfc_gpd_server server;
	struct nfc_gpd_daemon daemon;
	double next = monotonic();
	int error = nfc_gpd_server_open(&server, socket, 0660);

	if (error) {
		fprintf(stderr, "nfc-daemon: cannot listen on %s: %s\n", socket,
			strerror(error));
		return 1;
	}
	nfc_gpd_session_init(&session, stderr);
	nfc_gpd_daemon_init(&daemon);
	while (!stop) {
		double wait = next - monotonic();

		if (wait <= 0) {
			nfc_gpd_session_update(&session, backend, realtime());
			nfc_gpd_session_snapshot(&session, realtime(),
						 &daemon.snapshot);
			next = monotonic() + interval;
			continue;
		}
		if (nfc_gpd_server_serve(&server, (int)ceil(wait * 1000),
					 nfc_gpd_daemon_handle, &daemon) < 0)
			break;
		if (daemon.forget) {
			daemon.forget = false;
			nfc_gpd_session_forget(&session);
			nfc_gpd_session_snapshot(&session, realtime(),
						 &daemon.snapshot);
		}
	}
	nfc_gpd_server_close(&server);
	nfc_gpd_daemon_free(&daemon);
	nfc_gpd_session_free(&session);
	return 0;
}

int main(int argc, char **argv)
{
	const char *socket = nfc_gpd_socket_default();
	const char *feed = getenv(NFC_GPD_FEED_ENV);
	struct nfc_gpd_backend backend;
	double interval = 0.5;
	int status;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--version") == 0) {
			puts(NFC_GPD_VERSION);
			return 0;
		} else if (strcmp(argv[i], "--help") == 0 ||
			   strcmp(argv[i], "-h") == 0) {
			fputs(USAGE
			      "\nFinds the NFC readers of the PC/SC service, "
			      "reads the tags put on them and serves them to "
			      "nfc on a Unix socket.\n",
			      stdout);
			return 0;
		} else if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
			socket = argv[++i];
		} else if (strcmp(argv[i], "--interval") == 0 && i + 1 < argc &&
			   parse_interval(argv[i + 1], &interval)) {
			i++;
		} else {
			fprintf(stderr,
				"nfc-daemon: unknown or incomplete argument: "
				"%s\n%s",
				argv[i], USAGE);
			return 2;
		}
	}
	if (feed && *feed ? nfc_gpd_feed_open(&backend, feed)
			  : nfc_gpd_pcsc_open(&backend)) {
		fputs("nfc-daemon: out of memory\n", stderr);
		return 1;
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
	signal(SIGPIPE, SIG_IGN);
	status = run(socket, interval, &backend);
	backend.free(backend.state);
	return status;
}
