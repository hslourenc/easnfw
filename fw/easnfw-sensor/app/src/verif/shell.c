#include "../app_info.h"
#include "../fw_upgrade.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/util.h>

/** Maximum image fragment size accepted by the shell command, in bytes. */
#define IMAGE_CHUNK_SIZE 32

/**
 * @brief Print a formatted EASNFW-CLI command response.
 *
 * @param shell Shell used to print the response.
 * @param command Name of the command being answered.
 * @param err Command result; nonzero indicates failure.
 * @param data Optional response data, included only on success.
 * @return The command result.
 */
static int respond(const struct shell *shell, const char *command, int err,
		   const char *data)
{
	if (err == 0 && data != NULL) {
		shell_print(shell, "EASNFW-CLI:RSP:BEGIN CMD=%s STATUS=0 RSPDATA=%s EASNFW-CLI:RSP:END",
			    command, data);
	} else {
		shell_print(shell, "EASNFW-CLI:RSP:BEGIN CMD=%s STATUS=%d EASNFW-CLI:RSP:END",
			    command, err == 0 ? 0 : 1);
	}
	return err;
}

/** @brief Handle the firmware version shell command. */
static int print_fw_ver(const struct shell *shell, size_t argc, char **argv)
{
	if (argc != 2 || strcmp(argv[1], "sensor") != 0) {
		return respond(shell, "print_fw_ver", -EINVAL, NULL);
	}
	return respond(shell, "print_fw_ver", 0, app_info_version());
}

/** @brief Decode and write a firmware image fragment from a shell command. */
static int fw_img_data(const struct shell *shell, size_t argc, char **argv)
{
	uint8_t data[IMAGE_CHUNK_SIZE];
	char *end;
	unsigned long offset;
	size_t len;

	if (argc != 4 || strcmp(argv[1], "sensor") != 0 ||
	    strlen(argv[2]) == 0 || strlen(argv[2]) > sizeof(data) * 2 ||
	    strlen(argv[2]) % 2 != 0) {
		return respond(shell, "fw_img_data", -EINVAL, NULL);
	}
	errno = 0;
	offset = strtoul(argv[3], &end, 10);
	if (errno != 0 || *argv[3] == '\0' || *end != '\0' || argv[3][0] == '-') {
		return respond(shell, "fw_img_data", -EINVAL, NULL);
	}
	len = hex2bin(argv[2], strlen(argv[2]), data, sizeof(data));
	if (len != strlen(argv[2]) / 2) {
		return respond(shell, "fw_img_data", -EINVAL, NULL);
	}
	return respond(shell, "fw_img_data", fw_upgrade_write(offset, data, len), NULL);
}

/** @brief Handle the test upgrade request shell command. */
static int fw_upgrade(const struct shell *shell, size_t argc, char **argv)
{
	if (argc != 2 || strcmp(argv[1], "sensor") != 0) {
		return respond(shell, "fw_upgrade", -EINVAL, NULL);
	}
	return respond(shell, "fw_upgrade", fw_upgrade_request(), NULL);
}

/** @brief Respond to the reset shell command and reboot. */
static int reset(const struct shell *shell, size_t argc, char **argv)
{
	if (argc != 2 || strcmp(argv[1], "sensor") != 0) {
		return respond(shell, "reset", -EINVAL, NULL);
	}
	respond(shell, "reset", 0, NULL);
	k_sleep(K_MSEC(100));
	sys_reboot(SYS_REBOOT_COLD);
	return 0;
}

SHELL_CMD_REGISTER(print_fw_ver, NULL, "Print firmware version", print_fw_ver);
SHELL_CMD_REGISTER(fw_img_data, NULL, "Write image data", fw_img_data);
SHELL_CMD_REGISTER(fw_upgrade, NULL, "Request firmware upgrade", fw_upgrade);
SHELL_CMD_REGISTER(reset, NULL, "Reset firmware", reset);