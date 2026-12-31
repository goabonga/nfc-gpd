/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "nfc-gpd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

typedef struct run {
	int status;
	char out[4096], err[4096];
} run;

static void slurp(FILE *f, char *buf, size_t cap)
{
	size_t n = 0;

	if (fseek(f, 0, SEEK_SET) == 0)
		n = fread(buf, 1, cap - 1, f);
	buf[n] = '\0';
	fclose(f);
}

static run cli(int argc, const char *const *args)
{
	run r;
	char *argv[8];
	FILE *out = tmpfile(), *err = tmpfile();

	if (!out || !err) {
		perror("tmpfile");
		exit(1);
	}
	for (int i = 0; i < argc; i++)
		argv[i] = (char *)args[i];
	argv[argc] = NULL;
	r.status = nfc_gpd_cli(argc, argv, out, err);
	slurp(out, r.out, sizeof(r.out));
	slurp(err, r.err, sizeof(r.err));
	return r;
}

static void test_version(void)
{
	const char *args[] = {"nfc", "--version"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strcmp(r.out, NFC_GPD_VERSION "\n") == 0);
	CHECK(r.err[0] == '\0');
}

static void test_interface(void)
{
	const char *args[] = {"nfc"};
	run r = cli(1, args);

	CHECK(r.status == -1);
	CHECK(r.out[0] == '\0');
	CHECK(r.err[0] == '\0');
}

static void test_display_options(void)
{
	const char *args[] = {"nfc", "--ascii", "--no-color"};
	const char *version[] = {"nfc", "--no-color", "--version"};
	const char *late[] = {"nfc", "--version", "--ascii"};
	run r;

	unsetenv("CTUI_ASCII");
	unsetenv("NO_COLOR");
	r = cli(3, args);
	CHECK(r.status == -1);
	CHECK(r.out[0] == '\0' && r.err[0] == '\0');
	CHECK(getenv("CTUI_ASCII") != NULL);
	CHECK(getenv("NO_COLOR") != NULL);
	r = cli(3, version);
	CHECK(r.status == 0);
	CHECK(strcmp(r.out, NFC_GPD_VERSION "\n") == 0);
	r = cli(3, late);
	CHECK(r.status == 2);
	unsetenv("CTUI_ASCII");
	unsetenv("NO_COLOR");
}

/* The socket the environment names, empty when it names none. */
static const char *socket_env(void)
{
	const char *value = getenv("NFC_GPD_SOCKET");

	return value ? value : "";
}

static void test_socket(void)
{
	const char *ui[] = {"nfc", "--socket", "/tmp/one.sock", "--ascii"};
	const char *once[] = {"nfc", "--socket", "/nonexistent/x.sock",
			      "--once"};
	const char *env[] = {"nfc", "--once"};
	const char *missing[] = {"nfc", "--socket"};
	const char *empty[] = {"nfc", "--socket", ""};
	const char *late[] = {"nfc", "--once", "--socket", "/tmp/one.sock"};
	const char *more[] = {"nfc", "--once", "now"};
	run r;

	unsetenv("NFC_GPD_SOCKET");
	/* The interface is given the socket through the environment. */
	r = cli(4, ui);
	CHECK(r.status == -1);
	CHECK(r.out[0] == '\0' && r.err[0] == '\0');
	CHECK(strcmp(socket_env(), "/tmp/one.sock") == 0);
	unsetenv("CTUI_ASCII");
	/* Without a daemon, --once says so and fails. */
	r = cli(4, once);
	CHECK(r.status == 1);
	CHECK(r.out[0] == '\0');
	CHECK(strcmp(r.err,
		     "nfc: nfc-daemon does not answer on /nonexistent/x.sock: "
		     "No such file or directory\n") == 0);
	/* The variable names the socket when the option does not. */
	setenv("NFC_GPD_SOCKET", "/nonexistent/env.sock", 1);
	r = cli(2, env);
	CHECK(r.status == 1);
	CHECK(strstr(r.err, " on /nonexistent/env.sock: "));
	r = cli(2, missing);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: nfc", 10) == 0);
	r = cli(3, empty);
	CHECK(r.status == 2);
	r = cli(4, late);
	CHECK(r.status == 2);
	r = cli(3, more);
	CHECK(r.status == 2);
	CHECK(strcmp(socket_env(), "/nonexistent/env.sock") == 0);
	unsetenv("NFC_GPD_SOCKET");
}

static void test_help(void)
{
	const char *args[] = {"nfc", "--help"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strncmp(r.out, "Usage: nfc", 10) == 0);
	CHECK(strstr(r.out, "--ascii") && strstr(r.out, "--no-color"));
	CHECK(strstr(r.out, "--socket PATH") && strstr(r.out, "--once"));
	CHECK(r.err[0] == '\0');
}

static void test_dump_config(void)
{
	const char *args[] = {"nfc", "--dump-config"};
	run r = cli(2, args);

	CHECK(r.status == 0);
	CHECK(strncmp(r.out, "# nfc-gpd configuration", 23) == 0);
	CHECK(strstr(r.out, "[keybindings]\nhelp = [\"F1\", \"?\"]\n") != NULL);
	CHECK(strstr(r.out, "[theme]\n") != NULL);
	CHECK(r.err[0] == '\0');
}

static void test_check_config(void)
{
	char home[] = "/tmp/nfc-gpd-cli-XXXXXX", folder[256], path[320];
	const char *args[] = {"nfc", "--check-config"};

	if (!mkdtemp(home)) {
		CHECK(!"mkdtemp");
		return;
	}
	snprintf(folder, sizeof(folder), "%s/nfc-gpd", home);
	snprintf(path, sizeof(path), "%s/config.toml", folder);
	setenv("XDG_CONFIG_HOME", home, 1);
	run r = cli(2, args);
	CHECK(r.status == 0);
	CHECK(strcmp(r.out, "Configuration valid: defaults\n") == 0);

	mkdir(folder, 0700);
	FILE *f = fopen(path, "w");
	if (f) {
		fputs("[keybindings]\nquit = \"x\"\n", f);
		fclose(f);
	}
	r = cli(2, args);
	CHECK(r.status == 0);
	CHECK(strstr(r.out, path) != NULL);

	f = fopen(path, "w");
	if (f) {
		fputs("[colours]\n", f);
		fclose(f);
	}
	r = cli(2, args);
	CHECK(r.status == 1);
	CHECK(strncmp(r.err, "nfc: ", 5) == 0);
	CHECK(strstr(r.err, "unknown configuration table") != NULL);
	unlink(path);
	rmdir(folder);
	rmdir(home);
	unsetenv("XDG_CONFIG_HOME");
}

static void test_invalid_arguments(void)
{
	const char *unknown[] = {"nfc", "--unknown"};
	const char *extra[] = {"nfc", "--version", "extra"};
	run r = cli(2, unknown);

	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: nfc", 10) == 0);
	CHECK(r.out[0] == '\0');
	r = cli(3, extra);
	CHECK(r.status == 2);
	CHECK(strncmp(r.err, "Usage: nfc", 10) == 0);
}

int main(void)
{
	test_version();
	test_interface();
	test_display_options();
	test_socket();
	test_help();
	test_dump_config();
	test_check_config();
	test_invalid_arguments();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
