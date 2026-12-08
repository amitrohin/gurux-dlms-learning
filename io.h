// vi: ts=4:sts=4:sw=4:et:noai:nosi:nu:syn=off

#ifndef __IO_H__
#define __IO_H__

#include <stdlib.h>
#include <sys/types.h>
#include <errno.h>
#include <termios.h>

typedef struct io {
    int nref;
#define IO_CLOSE_FD       1
#define IO_FREE_DEV       2
#define IO_SERIAL         4
#define IO_TERMIOS_VALID  8
    unsigned int flags;
    int fd;
    size_t len;
    size_t pos;
    uint8_t buf[512];
    speed_t speed;
    char *dev;
    struct termios tios;
} IO;

#define IO_INITIALIZER(io) \
    { \
        .nref = 1, \
        .fd = -1, \
        .flags = 0, \
        .len = 0, \
        .pos = 0, \
        .speed = 0, \
        .dev = NULL, \
        .tios = {0} \
    }

void    IO_init(IO *io);
IO *    IO_create();

void    IO_init_fd(IO *io, char *dev, int fd, int flags);
IO *    IO_create_fds(char *dev, int fd, int flags);

int     IO_init_serial(IO *io, char *dev, speed_t speed, int flags);
IO *    IO_create_serial(char *dev, speed_t speed, int flags);

void    IO_fini(IO *io);

static void STATIC_IO_cleanup(IO **iop) { IO_fini(*iop); }
#define STATIC_IO_CLEANUP(io) \
    IO *AUTONAME __attribute__((cleanup(STATIC_IO_cleanup), unused)) = &(io)

inline IO *IO_attach(IO *io) {
    assert(io->nref > 0);
    io->nref++;
    return io;
}
inline void IO_detach(IO *io) {
    assert(io->nref > 0);
    if (io->nref == 1) {
        IO_fini(io);
        free(io);
    } else
        io->nref--;

}

ssize_t IO_read(IO *io, void *buf, size_t cap);
ssize_t IO_fill(IO *io);

inline int IO_getc(IO *io) {
    if (io->pos < io->len)
        return io->buf[io->pos++];
    ssize_t rc = IO_fill(io);
    if (rc <= 0) {
        if (!rc)
            errno = 0;
        return -1;
    }
    return io->buf[io->pos++];
}

#endif
