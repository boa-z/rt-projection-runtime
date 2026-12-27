#define _DEFAULT_SOURCE
#include "linux_demo.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int demo_load_credential(const char *path, uint8_t *buffer, size_t capacity, size_t *length, bool private)
{
#ifdef AA_HEADLESS
    const int missing = -ENOENT, io_error = -EIO, invalid = -EINVAL;
#else
    const int missing = PROJECTION_ENOENT, io_error = PROJECTION_EIO, invalid = PROJECTION_EINVAL;
#endif
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return errno == ENOENT ? missing : io_error;
    int result = invalid;
    struct stat attributes;
    if (fstat(fd, &attributes) == 0 && S_ISREG(attributes.st_mode) &&
        attributes.st_size > 0 && (uintmax_t)attributes.st_size <= capacity &&
        (!private || (attributes.st_uid == geteuid() && (attributes.st_mode & 0077) == 0)))
    {
        size_t used = 0;
        size_t expected = (size_t)attributes.st_size;
        while (used < expected)
        {
            ssize_t count = read(fd, buffer + used, expected - used);
            if (count < 0 && errno == EINTR)
                continue;
            if (count <= 0)
                break;
            used += (size_t)count;
        }
        uint8_t extra;
        ssize_t count;
        do
            count = read(fd, &extra, sizeof(extra));
        while (count < 0 && errno == EINTR);
        if (used == expected && count == 0)
        {
            *length = used;
            result = 0;
        }
        else
            result = io_error;
    }
    close(fd);
    return result;
}
