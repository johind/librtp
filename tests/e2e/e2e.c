/* SPDX-License-Identifier: Apache-2.0 */
#include "e2e.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <arpa/inet.h>
#include <assert.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

pid_t e2e_spawn(char *const argv[], const char *output_path)
{
    posix_spawn_file_actions_t actions;
    pid_t pid;

    assert(posix_spawn_file_actions_init(&actions) == 0);
    if (output_path != NULL)
    {
        assert(posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, output_path,
                                                O_WRONLY | O_CREAT | O_TRUNC, 0644) == 0);
    }
    if (posix_spawnp(&pid, argv[0], &actions, NULL, argv, environ) != 0)
    {
        fprintf(stderr, "cannot start %s\n", argv[0]);
        assert(0);
    }
    posix_spawn_file_actions_destroy(&actions);
    return pid;
}

int e2e_exited(pid_t pid, int *status)
{
    int raw;
    const pid_t result = waitpid(pid, &raw, WNOHANG);

    assert(result >= 0);
    if (result == 0)
    {
        return 0;
    }
    *status = WIFEXITED(raw) ? WEXITSTATUS(raw) : -1;
    return 1;
}

int e2e_wait(pid_t pid, int seconds)
{
    int status;

    for (long waited = 0; waited < seconds * 1000L; waited += 10)
    {
        if (e2e_exited(pid, &status))
        {
            return status;
        }
        e2e_sleep_ms(10);
    }
    fprintf(stderr, "process %ld did not exit within %d s\n", (long)pid, seconds);
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    return -1;
}

size_t e2e_read_file(const char *path, uint8_t *buffer, size_t capacity)
{
    FILE *file = fopen(path, "rb");
    size_t size;

    assert(file != NULL);
    size = fread(buffer, 1u, capacity, file);
    assert(fgetc(file) == EOF && ferror(file) == 0);
    fclose(file);
    return size;
}

void e2e_path(char *path, size_t capacity, const char *directory, const char *name)
{
    const int length = snprintf(path, capacity, "%s/%s", directory, name);

    assert(length > 0 && (size_t)length < capacity);
}

struct sockaddr_in e2e_loopback(uint16_t port)
{
    struct sockaddr_in address;

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    assert(inet_pton(AF_INET, "127.0.0.1", &address.sin_addr) == 1);
    return address;
}

void e2e_sleep_ms(long milliseconds)
{
    const struct timespec duration = {milliseconds / 1000L, (milliseconds % 1000L) * 1000000L};

    nanosleep(&duration, NULL);
}
