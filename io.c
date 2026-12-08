// vi: ts=4:sts=4:sw=4:et:noai:nosi:nu:syn=off

#include <sys/uio.h>
#include <termios.h>
#include <fcntl.h>

#include "foo.h"
#include "io.h"

void IO_init(IO *io) {
    io->nref = 1;
    io->fd = -1;
    io->flags = 0;
    io->len = 0;
    io->pos = 0;
    io->speed = 0;
    io->dev = NULL;
    memset(&io->tios, 0, sizeof io->tios);
}

void IO_init_fd(IO *io, char *dev, int fd, int flags) {
    IO_init(io);
    io->fd = fd;
    io->dev = dev;
    io->flags |= flags & (IO_CLOSE_FD|IO_FREE_DEV);
}

int IO_init_serial(IO *io, char *dev, speed_t speed, int flags) {
    struct termios raw;

    IO_init(io);
    io->flags |= IO_SERIAL;
    io->dev = dev;
    io->speed = speed;
    io->flags |= flags & (IO_CLOSE_FD|IO_FREE_DEV);
    io->fd = open(io->dev, O_RDWR | O_NOCTTY);
    if (io->fd < 0)
        egoto2(E0, errno, "open(): %s", io->dev);
    io->flags |= IO_CLOSE_FD;
    if (tcgetattr(io->fd, &io->tios) < 0)
        egoto2(E0, errno, "tcgetattr(): %s", io->dev);
    io->flags |= IO_TERMIOS_VALID;
    raw = io->tios;
    if (cfsetspeed(&raw, io->speed) < 0)
        egoto2(E0, errno, "cfsetspeed(): %s: speed = %d", io->dev, io->speed);
    cfmakeraw(&raw);
    raw.c_cflag |= CLOCAL;
    printf("MIN = %d, TIME = %d\n", raw.c_cc[VMIN], raw.c_cc[VTIME]);
    if (tcsetattr(io->fd, TCSAFLUSH, &raw) < 0)
        egoto2(E0, errno, "tcsetattr(): %s", io->dev);
    return 0;

E0: IO_fini(io);
    return -1;
}

void IO_fini(IO *io) {
    if (io->nref != 1)
        panic("Количество ссылок на объект io должно быть равно 1 "
            "(имеем %d).", io->nref);
    if (io->fd != -1) {
        if ((io->flags & IO_SERIAL) && (io->flags & IO_TERMIOS_VALID))
            if (tcsetattr(io->fd, TCSANOW, &io->tios) < 0)
                elog2(errno, "tcsetattr(TCSANOW): %s", io->dev);
        if (io->flags & IO_CLOSE_FD)
            close(io->fd);
    }
    if ((io->flags & IO_FREE_DEV) && io->dev)
        free(io->dev);
}

IO *IO_create() {
    IO *io = malloc(sizeof(IO));
    if (io)
        IO_init(io);
    else
        elog2(errno, "malloc()");
    return io;
}

IO *IO_create_fd(char *dev, int fd, int flags) {
    IO *io = malloc(sizeof(IO));
    if (io)
        IO_init_fd(io, dev, fd, flags);
    else
        elog2(errno, "malloc()");
    return io;
}

IO *IO_create_serial(char *dev, speed_t speed, int flags) {
    IO *io = malloc(sizeof(*io));
    if (io) {
        if (IO_init_serial(io, dev, speed, flags)) {
            IO_fini(io);
            free(io);
            io = NULL;
        }
    } else
        elog2(errno, "malloc()");
    return io;
}

extern inline IO *IO_attach(IO *io);
extern inline void IO_detach(IO *io);

ssize_t IO_read(IO *io, void *buf, size_t cap) {
    size_t nbytes = 0;
    uint8_t *dst;       /* uint8_t нужно для арифметики указателя */
    size_t dst_cap;
    size_t size, ncopy;
    struct iovec iov[2];
    ssize_t br;

    if (!cap)
        eret2_set(-1, EINVAL, "Размер буфера записи не может быть 0.");
    dst = buf;
    dst_cap = cap;
    size = io->len - io->pos;
    if (!size) 
        io->len = io->pos = 0;
    else {
        ncopy = size;
        if (ncopy > dst_cap)
            ncopy = dst_cap;
        memcpy(dst, io->buf + io->pos, ncopy);
        nbytes += ncopy;
        io->pos += ncopy;
        if (io->pos == io->len)
            io->pos = io->len = 0;
        if (nbytes == cap)
            return nbytes;
        dst += ncopy;
        dst_cap -= ncopy;
    }
    assert(io->pos == 0 && io->len == 0);
    iov[0].iov_base = dst;
    iov[0].iov_len = dst_cap;
    iov[1].iov_base = io->buf;
    iov[1].iov_len = sizeof(io->buf);
    br = readv(io->fd, iov, 2);
    if (br < 0) {
        if (nbytes)
            return nbytes;
        if (errno == EAGAIN || errno == EINTR)
            elog2(errno, "readv()");
        return -1;
    }
    if (!br)
        return nbytes;
    if ((size_t)br <= dst_cap)
        nbytes += br;
    else {
        nbytes += dst_cap;
        io->len = br - dst_cap;
    }
    return nbytes;
}

ssize_t IO_fill(IO *io) {
    assert(io->pos == io->len);
    io->pos = 0;
    io->len = 0;

    ssize_t br = read(io->fd, io->buf, sizeof(io->buf));
    if (br < 0) {
        if (errno != EAGAIN && errno != EINTR)
            elog2(errno, "read()");
    } else
        io->len = (size_t)br;
    return br;
}

extern inline int IO_getc(IO *io);
