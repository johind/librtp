/* SPDX-License-Identifier: Apache-2.0 */
#ifndef RTP_E2E_H
#define RTP_E2E_H

#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/* Process and file helpers for the end-to-end tests, which check librtp against independent
 * RTP implementations. Each helper fails the test with assert instead of returning an error. */

/* Starts argv[0], found on PATH. Its standard output goes to output_path, if given. */
pid_t e2e_spawn(char *const argv[], const char *output_path);
/* Waits up to the given seconds and returns the exit status; kills the process on timeout. */
int e2e_wait(pid_t pid, int seconds);
/* Returns nonzero once the process has exited, and stores its exit status. */
int e2e_exited(pid_t pid, int *status);
/* Reads the whole file, which must fit, and returns its size. */
size_t e2e_read_file(const char *path, uint8_t *buffer, size_t capacity);
/* Writes directory/name into path. */
void e2e_path(char *path, size_t capacity, const char *directory, const char *name);
/* A loopback IPv4 address with the given port. */
struct sockaddr_in e2e_loopback(uint16_t port);
/* Sleeps for the given milliseconds. */
void e2e_sleep_ms(long milliseconds);

#endif
