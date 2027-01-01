// Makes files on this computer as strict as those of a real 3DS, where reading past the end is an error. Linked with --wrap=read.
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

ssize_t __real_read(int fd, void *out, size_t n);
ssize_t __wrap_read(int fd, void *out, size_t n)
{
    struct stat s;
    off_t at = lseek(fd, 0, SEEK_CUR);
    if (n && !fstat(fd, &s) && S_ISREG(s.st_mode) && at > s.st_size) {
        fprintf(stderr, "read past the end: at %ld of %ld\n", (long)at, (long)s.st_size);
        errno = EIO;
        return -1;
    }
    return __real_read(fd, out, n);
}
