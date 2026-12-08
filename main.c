// vi: ts=4:sts=4:sw=4:et:noai:nosi:nu:syn=off

#include <stdlib.h>
#include <limits.h>
#include <stdio.h>
#include <getopt.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <termios.h>
#include <signal.h>

#include "foo.h"
#include "hdlc.h"

static void usage(int code, const char *progname) __attribute__((noreturn));
static int getnum(int *num, const char *s, int base);

static char *progname;
static int serial;
static char *dev;
static speed_t speed;
static IO io[1] = { IO_INITIALIZER(io[0]) };
static HDLC_FRAMER framer[1];
static HDLC_MUX mux[1];
static volatile sig_atomic_t do_exit;
static void sig_exit(int sig __attribute__((unused))) {
    do_exit = 1;
}


int main(int argc, char *argv[]) {
    STATIC_IO_CLEANUP(io[0]);

    progname = ({
        char *p = strrchr(argv[0], '/');
        p ? p + 1 : argv[0];
    });

    do {
        struct sigaction sa = {0};
        sa.sa_handler = sig_exit;
        if (sigaction(SIGINT, &sa, NULL))
            egoto2(E0, errno, "sigaction(): SIGINT");
        if (sigaction(SIGTERM, &sa, NULL))
            egoto2(E0, errno, "sigaction(): SIGTERM");
    } while (0);

    serial = 0;
    static struct option opts[] = {
        {"line", required_argument, NULL, 'l'},
        {"speed", required_argument, NULL, 's'},
        {NULL, 0, NULL, 0}
    };
    for (int c;;) {
        c = getopt_long(argc, argv, "l:s:", opts, NULL);
        if (c == -1) {
            break;
        } else if (c == 'l') {
            serial = 1;
            char const *fmt = "%s";
            if (*optarg != '/') 
                fmt = "/dev/%s";
            if (asprintf(&dev, fmt, optarg) < 0)
                egoto2(E0, errno, "asprintf(): %s", optarg);
        } else if (c == 's') {
            speed = 0;
            if (getnum((int *)&speed, optarg, 10))
                goto E0;
        } else
            usage(1, progname);
    }
    argc -= optind;
    argv += optind;

    if (serial) {
        if (IO_init_serial(io, dev, B9600, 0))
            goto E0;
    } else
        IO_init_fd(io, "stdin/stdout", 0, 0);

    HDLC_FRAMER_init(framer);
    HDLC_MUX_init(mux);

    while (!do_exit) {
        int rc = HDLC_FRAMER_update(framer, io);
        if (rc < 0) {
            if (errno == EINTR)
                continue;
            egoto2(E0, errno, "HDLC_FRAMER_update() failed.");
        }
        if (!rc)
            break;
        if (rc == 1) {
            HDLC_AUTOPTR(hdlc);
            HDLC_SESS_AUTOPTR(sess);

            hdlc = HDLC_FRAMER_get_hdlc(framer);
            assert(hdlc);
            /* HDLC_dump_frame(hdlc); */

            /* fprintf(stdout, "[1] hdlc = "); HDLC_dump(hdlc, stdout, 0); fprintf(stdout, "\n"); */

            HDLC_FRAMER_reset(framer);

            if (hdlc->control.type == HDLC_U && hdlc->control.u.cmd == HDLC_U_SNRM) {
                HDLC_XID_PARAMS xid_params[1];
                if (HDLC_XID_PARAMS_parse(xid_params, hdlc->frame.buf +
                        hdlc->payload_offset, hdlc->payload_len))
                {
                    printf(
                        "hdlc.u.snrm.xid.max_info_tx: %u\n"
                        "hdlc.u.snrm.xid.max_info_rx: %u\n"
                        "hdlc.u.snrm.xid.win_size_tx: %u\n"
                        "hdlc.u.snrm.xid.win_size_rx: %u\n"
                        , xid_params->max_info_tx
                        , xid_params->max_info_rx
                        , xid_params->win_size_tx
                        , xid_params->win_size_rx
                    );
                }
            } else if (hdlc->control.type == HDLC_U && hdlc->control.u.cmd == HDLC_U_UA) {
                HDLC_XID_PARAMS xid_params[1];
                if (HDLC_XID_PARAMS_parse(xid_params, hdlc->frame.buf +
                        hdlc->payload_offset, hdlc->payload_len))
                {
                    printf(
                        "hdlc.u.snrm.xid.max_info_tx: %u\n"
                        "hdlc.u.snrm.xid.max_info_rx: %u\n"
                        "hdlc.u.snrm.xid.win_size_tx: %u\n"
                        "hdlc.u.snrm.xid.win_size_rx: %u\n"
                        , xid_params->max_info_tx
                        , xid_params->max_info_rx
                        , xid_params->win_size_tx
                        , xid_params->win_size_rx
                    );
                }
            } else if (hdlc->control.type == HDLC_I) {
                ;
            }
                    
            sess = HDLC_MUX_get_sess(mux, hdlc->DA, hdlc->SA);
            if (!sess) {
                int16_t llc_dsap, llc_ssap, llc_control;
                hdlc_addr_t client = HDLC_ADDR_INITIALIZER(client),
                    server = HDLC_ADDR_INITIALIZER(server);

                if (hdlc->DA.ulen > 0 && hdlc->DA.llen > 0) {
                    server = hdlc->DA;
                    client = hdlc->SA;
                } else if (hdlc->SA.ulen > 0 && hdlc->SA.llen > 0) {
                    server = hdlc->SA;
                    client = hdlc->DA;
                } else {
                    /* 1. I-frame: LLC-заголовок (E6 E6 00 / E6 E7 00) есть всегда в
                     *    первом (или единственном) кадре цепочки. Во 2-м, 3-м и
                     *    последующих сегментах той же цепочки LLC-заголовка уже нет.
                     * 2. S-frame: LLC-заголовка нет никогда (у этих кадров вообще
                     *    отсутствует информационное поле).
                     * 3. U-frame: LLC-заголовок есть только в кадрах типа UI
                     *    (Unnumbered Information, байт Control = 0x03 или 0x13 с
                     *    учетом P/F-бита). Во всех остальных U-frame (SNRM, UA, DISC,
                     *    DM, FRMR) LLC-заголовка нет.
                     */
                    uint8_t *p = MBUF_data(&hdlc->frame) + hdlc->payload_offset;
                    if (hdlc->control.type == HDLC_I) {
                        if (hdlc->payload_len < 3)
                            /* [!] маленький пакет по которому нельзя построить
                             * сессию, т.к. не понятно кто клиент, а кто сервер.
                             */
                            continue;
                        /* DSAP - Destination Link Service Access Point */
                        llc_dsap = -1;
                        if (p[0] != 0xe6) {
                            elog("Недопустимое значение "
                                "Destination LSAP: 0x%02x (Должно всегда быть "
                                "0xe6).", p[0]);
                            continue;
                        }
                        llc_dsap = p[0];

                        /* SSAP - Source Link Service Access Point */
                        /* 0xe6 - request, 0xe7 - response */
                        llc_ssap = -1;
                        if (p[1] == 0xe6) {
                            hdlc->llc_ssap = p[1];
                            client = hdlc->SA;
                            server = hdlc->DA;
                        } else if (p[1] == 0xe7) {
                            hdlc->llc_ssap = p[1];
                            client = hdlc->DA;
                            server = hdlc->SA;
                        } else
                            continue;

                        llc_control = -1;
                        if (p[2] != 0) {
                            elog("LLC Quality/Control байт всегда должен "
                                "быть 0, но получен 0x%02x.", p[2]);
                            continue;
                        }
                        llc_control = p[2];

                        hdlc->llc_dsap = llc_dsap;
                        hdlc->llc_ssap = llc_ssap;
                        hdlc->llc_control = llc_control;
                    } else if (hdlc->control.type == HDLC_U) {
                        switch (hdlc->control.u.cmd) {
                            case HDLC_U_SNRM:   // Set Normal Response Mode
                            case HDLC_U_DISC:   // Disconnect
                            case HDLC_U_SIM:    // Set Initialization Mode (редко)
                                client = hdlc->SA;
                                server = hdlc->DA;
                                break;
                            case HDLC_U_UA:     // Unnumbered Acknowledge
                            case HDLC_U_DM:     // Disconnected Mode
                            case HDLC_U_FRMR:   // Frame Reject
                            //case HDLC_U_RD:     // Request Disconnect
                            //case HDLC_U_RIM:    // Request Initialization Mode
                                client = hdlc->DA;
                                server = hdlc->SA;
                                break;
                            default:
                                continue;
                        }
                    }
                }
                sess = HDLC_SESS_create(HDLC_MONITOR, client, server);
                if (!sess)
                    egoto2(E0, errno, "HDLC_SESS_create() failed.");

                log("--> New hdlc session:");
                fprintf(stdout, "sess = "); HDLC_SESS_dump(sess, stdout, 0); fprintf(stdout, "\n");
                HDLC_MUX_set_sess(mux, sess);
            } else {
                log("--> Found hdlc session:");
                fprintf(stdout, "sess = "); HDLC_SESS_dump(sess, stdout, 0); fprintf(stdout, "\n");
            }
            assert(sess);

            int hsu_rc = HDLC_SESS_update(sess, hdlc);
            if (hsu_rc < 0)
                elog("HDLC_SESS_update() failed");

        } /* rc == 1 */
    }
    HDLC_FRAMER_fini(framer);
    HDLC_MUX_fini(mux);
    if ((io->flags & IO_SERIAL) && (io->flags & IO_TERMIOS_VALID)) {
        if (tcsetattr(io->fd, TCSAFLUSH, &io->tios) < 0) {
            /* [!] при ошибке повторно вызовется в cleanup с TCSANOW */
            elog2(errno, "tcsetattr(TCSAFLUSH): %s", io->dev);
        } else
            io->flags &= ~IO_TERMIOS_VALID;
    }
    if (dev)
        free(dev);
    return 0;

E0: 
    HDLC_FRAMER_fini(framer);
    HDLC_MUX_fini(mux);
    if (dev)
        free(dev);
    return -1;
}

static void __attribute__((noreturn)) usage(int code, const char *progname) {
    printf("%s [-h|--help] [-l|--line line_port] [-s|--speed line_speed]\n",
        progname);
    exit(code);
}

static int getnum(int *num, const char *s, int base) {
    long n;
    char *eptr;

    errno = 0;
    n = strtol(s, &eptr, base);
    if ((!n && errno == EINVAL) || ((n == LONG_MIN || n == LONG_MAX) && errno == ERANGE))
        eret2(-1, errno, "strtol(): %s", s);
    while (isspace(*eptr))
        eptr++;
    if (*eptr)
        eret(-1, "strtol(): %s: trailing garbage.", s);
    if (n < INT_MIN || n > INT_MAX)
        eret2(-1, ERANGE, "strtol(): %s", s);
    *num = n;
    return 0;
}

