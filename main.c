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

#include "foo.h"
#include "hdlc.h"

static void usage(int code, const char *progname) __attribute__((noreturn));
static int getnum(int *num, const char *s, int base);

static char *progname;
static struct line {
    FILE *fp;
#define LINE_TERMIOS_VALID  1
    int flags;
    int speed;
    char dev[24];
    struct termios tios;
} line = {
    .speed = 9600,
    .dev = "/dev/cuau0",
};

int main(int argc, char *argv[]) {
    progname = ({
        char *p = strrchr(argv[0], '/');
        p ? p + 1 : argv[0];
    });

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
            char const *fmt = "%s";
            if (*optarg != '/') 
                fmt = "/dev/%s";
            if (snprintf(line.dev, sizeof line.dev, fmt, optarg) >= sizeof line.dev)
                egoto(E0, "%s: line too long.", optarg);
        } else if (c == 's') {
            if (getnum(&line.speed, optarg, 10))
                goto E0;
        } else
            usage(1, progname);
    }
    argc -= optind;
    argv += optind;

#define XXX 1

#ifndef XXX
    printf("%s, %d\n", line.dev, line.speed);

    line.fp = fopen(line.dev, "w+");
    if (!line.fp)
        egoto2(E0, errno, "fopen(): %s", line.dev);
    if (tcgetattr(fileno(line.fp), &line.tios) < 0)
        egoto2(E0, errno, "tcgetattr(): %s", line.dev);
    line.flags |= LINE_TERMIOS_VALID;
    do {
        struct termios raw = line.tios;
        if (cfsetspeed(&raw, line.speed) < 0)
            egoto2(E0, errno, "cfsetspeed(): %s: speed = %d", line.dev, line.speed);
        cfmakeraw(&raw);
        printf("MIN = %d, TIME = %d\n", raw.c_cc[VMIN], raw.c_cc[VTIME]);
        if (tcsetattr(fileno(line.fp), TCSAFLUSH, &raw) < 0)
            egoto2(E0, errno, "tcsetattr(): %s", line.dev);
    } while (0);

    fprintf(line.fp, "");
 

    


    if (tcsetattr(fileno(line.fp), TCSAFLUSH, &line.tios) < 0)
        elog2(errno, "tcsetattr(): %s", line.dev);
    fclose(line.fp);
#endif

    /*
    typedef struict hdlc_sess {
        int16_t DA_upper;
        int16_t DA_lower;
        int16_t SA_upper;
        int16_t SA_lower;
        uint8_t ns;
        uint8_t nr;
    } HDLC_SESS;

    HDLC_SESS hdlc_sess[1];
    HDLC hdlc[1];
    int kq;
    struct kevent kev[2];

    kq = kqueue();
    if (kq < 0)
        egoto2(E0, errno, "kqueue()");
    EV_SET(&kev[0], fileno(fp), EVFILT_READ,  EV_ADD|EV_DISABLE, 0, 0, NULL);
    EV_SET(&kev[1], fileno(fp), EVFILT_WRITE, EV_ADD|EV_DISABLE, 0, 0, NULL);
    rc = kevent(kq, kev, sizeof kev/sizeof kev[0], kev, sizeof kev/sizeof kev[0], NULL);
    if (rc < 0)
        egoto2(E0, errno, "kevent()");
    for (int i = 0; i < rc; i++)
        if (kev[i].flags & EV_ERROR)
            egoto2_set(E0, (int)kev[i].data, "Не получилось создать событие %s.", 
                kev[i].filter == EVFILT_READ ? "чтения из потока" : "записи в поток");

    HDLC_SESS_init2(hdlc_sess, 1, 8574, 16, -1);
    HDLC_init(hdlc);

    hdlc->DA_upper = hdlc_sess->DA_upper;
    hdlc->DA_lower = hdlc_sess->DA_lower;
    hdlc->SA_upper = hdlc_sess->SA_upper;
    hdlc->SA_lower = hdlc_sess->SA_lower;
    hdlc->fragment_bit = 0;
    hdlc->control.type = HDLC_U;
    hdlc->control.u.cmd = HDLC_U_SNRM;
    hdlc->control.u.pf = 1;

    if (DHLC_build_frame(hdlc, payload, payload_len))
        egoto(E0, "DHLC_build_frame() failed.");

    HDLC_dump_frame(hdlc);



    buf = hdlc->frame.buf;
    len = hdlc->frame.len;
    while (1) {
        if (len) {
            size_t n = fwrite(buf, 1, len, fp);
            buf += n;
            len -= n;
        }
        if (!len)
            if (!fflush(fp))
                break;
        assert(ferror(fp));
        if (errno == EPIPE)
            break;
        if (errno != EAGAIN)
            egoto2(E0, errno, "fflush()")
        clearerr(fp);
        EV_SET(kev, fileno(fp), EVFILT_WRITE, EV_ENABLE|EV_DISPATCH, 0, 0, NULL);
        rc = kevent(kq, &kev[0], 1, &kev[0], 1, NULL);
        if (rc < 0)
            egoto2(E0, errno, "kevent()");
        assert(rc);
        if (kev[0].flags & EV_ERROR)
            egoto2_set(E0, (int)kev[0].data, "Не получилось активировать событие записи в поток.");
    }


    HDLC_IO hdlc_io[1];

    HDLC_IO_init(hdlc_io, fp);
    HDLC_build_frame(hdlc);

    HDLC_IO_send(hdlc_io, hdlc, timeout_ms);
    while (1) {
        rc = HDLC_IO_wait(hdlc_io);
        if (rc < 0) {
            if (errno == EAGAIN)
                continue;
            if (errno == ETIMEDWAIT)
                ...
            if (errno == EPIPE)
                ...
            ...
        }
        if (!rc)
            break;
        while (1) {
            HDLC *p = HDLC_IO_get_hdlc(hdlc_io);
            if (!p)
                break;
            DHLC_dump_frame(p);
        }
    }

    HDLC_IO_recv(hdlc_io, timeout_ms);
    while (1) {
        rc = HDLC_IO_wait(hdlc_io);
        if (rc < 0) {
            if (errno == EAGAIN)
                continue;
            if (errno == ETIMEDWAIT)
                ...
            if (errno == EPIPE)
                ...
            ...
        }
        if (!rc)
            break;
        while (1) {
            HDLC *p = HDLC_IO_get_hdlc(hdlc_io);
            if (!p)
                break;
            DHLC_dump_frame(p);
        }
        
    }
    

    0. timeout = 0 (нет ожидания)
    1. вычитываем принятые пакеты.
    2. пытаемся отправить.
        если ушло все - завершаемся.
        если нет 


    struct pollfd pfd[1] = {{.fd = fileno(fp), .events = POLLIN, .revents = 0}};

    buf = hdlc->frame.buf;
    len = hdlc->frame.len;
    while (1) {
        if (len) {
            size_t n = fwrite(buf, 1, len, fp);
            buf += n;
            len -= n;
        }
        if (!len)
            if (!fflush(fp))
                break;
        assert(ferror(fp));
        if (errno == EPIPE)
            break;
        if (errno != EAGAIN)
            egoto2(E0, errno, "fflush()")
        clearerr(fp);

        pfd[0].events |= POLLOUT;
        while (1) {
            rc = poll(pfd, 1, timeout_ms);
            if (rc < 0)
                if (errno == EINTR)
                    
                egoto2(E0, errno, "poll()");
            
        }
        
    }

    HDLC_fini(hdlc);
    HDLC_SESS_fini(hdlc_sess);



    IO io[1];
    HDLC_FRAMER framer[1];
    HDLC_SESS sess[1];
    ...
    HDLC_SESS_init(
        sess,
        HDLC_CLIENT,
        HDLC_ADDR_1B(16),       // локальный адрес
        HDLC_ADDR_4B(1, 8574)   // удаленный адрес
    )
    #if 0
    // В случае сервера и монитора, сессии создаются автоматически внутри HDLC_MUX
    sess = HDLC_SESS_create(
        HDLC_SERVER,            // или HDLC_MONITOR в случае монитора
        HDLC_ADDR_1B(16),       // локальный адрес
        HDLC_ADDR_4B(1, 8574)   // удаленный адрес
    )
    #endif
    ...
    while (1) {
        int f_rc = HDLC_FRAMER_update(framer, io);
        if (f_rc < 0)
            egoto2(E0, errno, "HDLC_FRAMER_update() failed.");
        else if (!f_rc)
            break;
        else if (f_rc == 1) {
            HDLC_AUTOPTR(hdlc);

            hdlc = HDLC_FRAMER_get_hdlc(framer);
            HDLC_dump_frame(hdlc);
            HDLC_FRAMER_reset(framer);  // после этого framer готов читать следующий пакет
            HDLC_detach(hdlc);
            hdlc = NULL;

            // Тут подразумевается, что HDLC_SESS_update()
            s_rc = HDLC_SESS_update(sess, hdlc);

            if (s_rc < 0) {
                if (errno == EAGAIN) {
                    // Пакет в sess->hdlc не собран полностью (не все
                    // фрагменты получены), и право на передачу не передано.
                    continue;
                }
                egoto2(E0, errno, "HDLC_SESS_update() failed.");
            } else if (!s_rc) {
                // изменилось состояние сессии
                if (sess->state == HDLC_STATE_NDM)
                    break;
                continue;
            } else if (s_rc == 1) {
                // пакет принят (возможно был собран из фрагментов
                // удаленная сторона передала токен, мы должны что-то отправить
                hdlc = HDLC_SESS_get_hdlc(sess);
                if (!HDLC_is_complete(hdlc)) {
                    HDLC_AUTOPTR(hdlc_rr);
                    hdlc_rr = HDLC_SESS_build_RR(sess);
                    HDLC_send(hdlc_rr);
                    continue;
                }
                ...
            }
        } else
            panic("Internal error");
    }
    ...
    */




    static IO io[1];
    static HDLC_FRAMER framer[1];
    static HDLC_MUX mux[1];

    IO_init(io, dup(STDIN_FILENO));
    HDLC_FRAMER_init(framer);
    HDLC_MUX_init(mux);

    while (1) {
        int rc = HDLC_FRAMER_update(framer, io);
        if (rc < 0)
            egoto2(E0, errno, "HDLC_FRAMER_update() failed.");
        if (!rc)
            break;
        if (rc == 1) {
            HDLC_AUTOPTR(hdlc);
            HDLC_SESS_AUTOPTR(sess);

            hdlc = HDLC_FRAMER_get_hdlc(framer);
            assert(hdlc);
            /* HDLC_dump_frame(hdlc); */

            fprintf(stdout, "[1] hdlc = ");
            HDLC_dump(hdlc, stdout, 0);
            fprintf(stdout, "\n");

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
                    uint8_t *p = hdlc->frame.buf + hdlc->payload_offset;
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

#if 0
                sess = HDLC_SESS_create();
                if (!sess)
                    egoto2(E1, errno, "HDLC_SESS_create() failed.");
                sess->client = client;
                sess->server = server;
                sess->hdlc = HDLC_attach(hdlc);



                    case HDLC_S:
                        break;
                    case HDLC_U:
                        if (hdlc->control.u.cmd == HDLC_U_UI)
                            expect_llc = 1;
                        break;
                }

                if (expect_llc) {
                    /* DSAP - Destination Link Service Access Point */
                    llc_dsap = -1;
                    if (p[0] != 0xe6)
                        egoto2_set(E0, EBADMSG, "Недопустимое значение "
                            "Destination LSAP: 0x%02x (Должно всегда быть "
                            "0xe6).", p[0]);
                    llc_dsap = p[0];

                    /* SSAP - Source Link Service Access Point */
                    /* 0xe6 - request, 0xe7 - response */
                    llc_ssap = -1;
                    if (p[1] == 0e6)
                        hdlc->llc_ssap = p[1];
                    else if (p[1] == 0xe7)
                        hdlc->llc_ssap = p[1];
                    else
                        egoto2_set(E0, EBADMSG, "Недопустимое значение "
                            "Source LSAP: 0x%02x (Должно быть 0xe6 или "
                            "0xe7).", p[1]);

                    llc_control = -1;
                    if (p[2] != 0)
                        egoto2_set("LLC Quality/Control байт всегда должен "
                            "быть 0, но получен 0x%02x.", p[2]);
                    llc_control = p[2];

                    hdlc->llc_dsap = llc_dsap;
                    hdlc->llc_ssap = llc_ssap;
                    hdlc->llc_control = llc_control;
                } else if (!hdlc->fragment_bit)

                /* XXX */
                DHLC_MUX_set(hdlc_mux, sess);
#endif
            }

            fprintf(stdout, "[2] hdlc = ");
            HDLC_dump(hdlc, stdout, 0);
            fprintf(stdout, "\n");


#if 0
            int rc = HDLC_SESS_update(sess, hdlc);
            if (rc < 0)
                egoto2(E0, errno, "HDLC_SESS_update() failed.");
            if (!rc)
                ...
            
            // HDLC_SESS_detach(sess);
#endif
        }
    }
    HDLC_FRAMER_fini(framer);
    HDLC_MUX_fini(mux);
    IO_fini(io);
    return 0;

E0: 
    HDLC_FRAMER_fini(framer);
    HDLC_MUX_fini(mux);
    IO_fini(io);

#ifndef XXX
    if (line.flags & LINE_TERMIOS_VALID)
        if (tcsetattr(fileno(line.fp), TCSAFLUSH, &line.tios) < 0)
            elog2(errno, "tcsetattr(): %s", line.dev);
    if (line.fp)
        fclose(line.fp);
#endif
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

