/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon.h"
#include "fixture.h"
#include "server.h"
#include "socket.h"

#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>

static void test_default(void)
{
	unsetenv("NFC_GPD_SOCKET");
	CHECK(strcmp(nfc_gpd_socket_default(),
		     "/run/nfc-gpd/nfc-daemon.sock") == 0);
	setenv("NFC_GPD_SOCKET", "/tmp/elsewhere.sock", 1);
	CHECK(strcmp(nfc_gpd_socket_default(), "/tmp/elsewhere.sock") == 0);
	setenv("NFC_GPD_SOCKET", "", 1);
	CHECK(strcmp(nfc_gpd_socket_default(), NFC_GPD_SOCKET_DEFAULT) == 0);
	unsetenv("NFC_GPD_SOCKET");
}

static void test_handle(void)
{
	struct nfc_gpd_daemon daemon;
	struct nfc_gpd_wire answer;
	struct nfc_gpd_reader request;

	nfc_gpd_daemon_init(&daemon);
	nfc_gpd_put_str(&daemon.snapshot, "snapshot");
	nfc_gpd_wire_init(&answer);
	nfc_gpd_reader_init(&request, "", 0);
	CHECK(nfc_gpd_daemon_handle(&daemon, NFC_GPD_FRAME_SNAPSHOT_REQUEST,
				    &request,
				    &answer) == NFC_GPD_FRAME_SNAPSHOT);
	CHECK(answer.size == daemon.snapshot.size);
	CHECK(memcmp(answer.data, daemon.snapshot.data, answer.size) == 0);
	CHECK(!daemon.forget);
	/* Forgetting is noted for whoever keeps the tags, and confirmed. */
	nfc_gpd_wire_clear(&answer);
	CHECK(nfc_gpd_daemon_handle(&daemon, NFC_GPD_FRAME_FORGET_REQUEST,
				    &request,
				    &answer) == NFC_GPD_FRAME_FORGOTTEN);
	CHECK(daemon.forget && answer.size == 0);
	/* Anything else gets no answer. */
	daemon.forget = false;
	CHECK(nfc_gpd_daemon_handle(&daemon, 99, &request, &answer) == 0);
	CHECK(nfc_gpd_daemon_handle(&daemon, NFC_GPD_FRAME_SNAPSHOT, &request,
				    &answer) == 0);
	CHECK(answer.size == 0 && !daemon.forget);
	nfc_gpd_wire_free(&answer);
	nfc_gpd_daemon_free(&daemon);
}

static void test_timeout(void)
{
	struct nfc_gpd_server server;
	struct nfc_gpd_daemon daemon;
	char path[4096];

	snprintf(path, sizeof(path), "%s/quiet.sock", fixture_root);
	CHECK(nfc_gpd_server_open(&server, path, 0600) == 0);
	nfc_gpd_daemon_init(&daemon);
	/* Nobody asks: the wait times out. */
	CHECK(nfc_gpd_server_serve(&server, 10, nfc_gpd_daemon_handle,
				   &daemon) == 0);
	nfc_gpd_daemon_free(&daemon);
	nfc_gpd_server_close(&server);
	/* The socket file goes with the server. */
	CHECK(access(path, F_OK) != 0);
}

static void test_stale_socket(void)
{
	struct nfc_gpd_server first, second;
	char path[4096];

	/* A socket file left by a daemon that is gone is replaced... */
	snprintf(path, sizeof(path), "%s/stale.sock", fixture_root);
	CHECK(nfc_gpd_server_open(&first, path, 0600) == 0);
	close(first.fd);
	CHECK(nfc_gpd_server_open(&second, path, 0600) == 0);
	nfc_gpd_server_close(&second);

	/* ...but nothing else is. */
	fixture_put("regular", "x");
	snprintf(path, sizeof(path), "%s/regular", fixture_root);
	CHECK(nfc_gpd_server_open(&second, path, 0600) == EADDRINUSE);
	{
		char too_long[300];

		memset(too_long, 'a', sizeof(too_long) - 1);
		too_long[sizeof(too_long) - 1] = '\0';
		CHECK(nfc_gpd_server_open(&second, too_long, 0600) ==
		      ENAMETOOLONG);
	}
}

/* Connects to the server at path; -1 when it cannot. */
static int connect_to(const char *path)
{
	struct sockaddr_un address;
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);

	CHECK(fd >= 0);
	CHECK(nfc_gpd_unix_address(&address, path) == 0);
	if (fd >= 0 && connect(fd, (const struct sockaddr *)&address,
			       sizeof(address)) != 0) {
		close(fd);
		fd = -1;
	}
	CHECK(fd >= 0);
	return fd;
}

static void test_clients(void)
{
	struct nfc_gpd_server server;
	struct nfc_gpd_daemon daemon;
	struct nfc_gpd_wire answer;
	char path[4096];
	int fd, type = 0;

	nfc_gpd_daemon_init(&daemon);
	nfc_gpd_put_str(&daemon.snapshot, "snapshot");
	snprintf(path, sizeof(path), "%s/clients.sock", fixture_root);
	CHECK(nfc_gpd_server_open(&server, path, 0600) == 0);
	/* A client that sends noise is dropped... */
	fd = connect_to(path);
	if (fd >= 0) {
		CHECK(write(fd, "garbage garbage garbage garbage", 32) == 32);
		CHECK(nfc_gpd_server_serve(&server, 1000, nfc_gpd_daemon_handle,
					   &daemon) == 1);
		close(fd);
	}
	/* ...and the next one served. */
	nfc_gpd_wire_init(&answer);
	fd = connect_to(path);
	if (fd >= 0) {
		CHECK(nfc_gpd_frame_send(fd, NFC_GPD_FRAME_SNAPSHOT_REQUEST,
					 NULL, 0) == 0);
		CHECK(nfc_gpd_server_serve(&server, 1000, nfc_gpd_daemon_handle,
					   &daemon) == 1);
		CHECK(nfc_gpd_frame_recv(fd, &type, &answer) == 0);
		CHECK(type == NFC_GPD_FRAME_SNAPSHOT);
		CHECK(answer.size == daemon.snapshot.size);
		close(fd);
	}
	fd = connect_to(path);
	if (fd >= 0) {
		CHECK(nfc_gpd_frame_send(fd, NFC_GPD_FRAME_FORGET_REQUEST, NULL,
					 0) == 0);
		CHECK(nfc_gpd_server_serve(&server, 1000, nfc_gpd_daemon_handle,
					   &daemon) == 1);
		CHECK(nfc_gpd_frame_recv(fd, &type, &answer) == 0);
		CHECK(type == NFC_GPD_FRAME_FORGOTTEN && answer.size == 0);
		CHECK(daemon.forget);
		close(fd);
	}
	nfc_gpd_wire_free(&answer);
	nfc_gpd_daemon_free(&daemon);
	nfc_gpd_server_close(&server);
}

int main(void)
{
	fixture_init();
	test_default();
	test_handle();
	test_timeout();
	test_stale_socket();
	test_clients();
	fixture_free();
	if (failures)
		return 1;
	puts("daemon tests passed");
	return 0;
}
