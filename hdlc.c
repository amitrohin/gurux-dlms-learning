// vi: ts=4:sts=4:sw=4:et:nu:syn=off:noai:nosi

#include <stdio.h>
#include <errno.h>
#include <inttypes.h>

#include "foo.h"
#include "mbuf.h"
#include "hdlc.h"


static char const *hdlc_type_strmap[] = {
    MAPENTRY(HDLC_I),
    MAPENTRY(HDLC_S),
    MAPENTRY(HDLC_U),
};

static inline char const *HDLC_strtype(enum hdlc_type type) {
    assert(type >= 0);
    assert(type < sizeof hdlc_type_strmap/sizeof hdlc_type_strmap[0]);
    return hdlc_type_strmap[type];
}

static char const *HDLC_S_strcmd(enum hdlc_s_cmd cmd) {
    char const *s = NULL;
    switch (cmd) {
        CASENTRY(s, HDLC_S_RR)
        CASENTRY(s, HDLC_S_RNR)
        CASENTRY(s, HDLC_S_REJ)
        CASENTRY(s, HDLC_S_SREJ)
        default:
            elog("Unknown HDLC S-frame command: %d", cmd);
    }
    return s;
}

static char const *HDLC_U_strcmd(enum hdlc_u_cmd cmd) {
    char const *s = NULL;
    switch (cmd) {
        CASENTRY(s, HDLC_U_UI)
        CASENTRY(s, HDLC_U_SNRM)
        CASENTRY(s, HDLC_U_DISC)
        CASENTRY(s, HDLC_U_UA)
        CASENTRY(s, HDLC_U_FRMR)
        CASENTRY(s, HDLC_U_DM)
        CASENTRY(s, HDLC_U_SIM)
        // CASENTRY(s, HDLC_U_RIM)
        // CASENTRY(s, HDLC_U_SARM)
        CASENTRY(s, HDLC_U_UP)
        CASENTRY(s, HDLC_U_SABM)
        // CASENTRY(s, HDLC_U_RD)
        CASENTRY(s, HDLC_U_SARME)
        CASENTRY(s, HDLC_U_SABME)
        CASENTRY(s, HDLC_U_RSET)
        CASENTRY(s, HDLC_U_XID)
        CASENTRY(s, HDLC_U_SNRME)
        CASENTRY(s, HDLC_U_TEST)
        CASENTRY(s, HDLC_U_UIH)
        default:
            elog("Unknown HDLC U-frame command: %d", cmd);
    }
    return s;
}

void HDLC_init(HDLC *hdlc) {
    hdlc->nref = 1;
    MBUF_init(&hdlc->frame);
    hdlc->length = 0;
    hdlc_addr_init(&hdlc->DA);
    hdlc_addr_init(&hdlc->SA);
    hdlc->fragment_bit = 0;
    hdlc->fragment_1st = 0;
    hdlc->control.type = -1;
    hdlc->payload_offset = -1;
    hdlc->payload_len = -1;
    hdlc->llc_dsap = -1;
    hdlc->llc_ssap = -1;
    hdlc->llc_control = -1;
    STAILQ_NEXT(hdlc, ent) = NULL;
    STAILQ_INIT(&hdlc->frag_head);
    if (MBUF_resize(&hdlc->frame, 128))
        elog("WARNING: Ошибка резервирования 128 байтов под hdlc фрейм.");
}

void HDLC_reset(HDLC *hdlc) {
    assert(hdlc->nref > 0);
    if (hdlc->nref != 1)
        panic("Очистить буфер можно только если на него никто кроме нас не ссылается.");
    assert(hdlc->frame.nref == 1);
    MBUF_reset(&hdlc->frame);
    hdlc->length = 0;
    hdlc_addr_init(&hdlc->DA);
    hdlc_addr_init(&hdlc->SA);
    hdlc->control.type = -1;
    hdlc->payload_offset = -1;
    hdlc->payload_len = -1;
    STAILQ_NEXT(hdlc, ent) = NULL;
    if (hdlc->fragment_1st) {
        HDLC *p = STAILQ_FIRST(&hdlc->frag_head);
        while (p) {
            HDLC *q = STAILQ_NEXT(p, frag_ent);
            HDLC_detach(p);
            p = q;
        }
        STAILQ_INIT(&hdlc->frag_head);
        hdlc->fragment_1st = 0;
    }
    hdlc->fragment_bit = 0;
}

void HDLC_fini(HDLC *hdlc) {
    assert(hdlc);
    assert(hdlc->nref == 1);
    MBUF_fini(&hdlc->frame);
    if (hdlc->fragment_1st) {
        HDLC *p = STAILQ_FIRST(&hdlc->frag_head);
        while (p) {
            HDLC *q = STAILQ_NEXT(p, frag_ent);
            HDLC_detach(p);
            p = q;
        }
        STAILQ_INIT(&hdlc->frag_head);
        hdlc->fragment_1st = 0;
    }
}

extern inline HDLC *HDLC_attach(HDLC *hdlc);
extern inline void HDLC_detach(HDLC *hdlc);
extern inline int HDLC_shared(HDLC *hdlc);

HDLC *HDLC_create() {
    HDLC *hdlc;

    hdlc = malloc(sizeof(HDLC));
    if (hdlc)
        HDLC_init(hdlc);
    else
        elog2(errno, "malloc(%zu)", sizeof(HDLC));
    return hdlc;
}

extern inline void HDLC_AUTOPTR_cleanup(HDLC **hdlc);
extern inline void HDLC_AUTOADDR_cleanup(HDLC (*hdlc)[1]);

int HDLC_is_complete(HDLC *hdlc) {
    assert(hdlc);
    int complete = 0;
    if (!hdlc->fragment_bit) {
        assert(!hdlc->fragment_1st);
        complete = 1;
    } else if (hdlc->fragment_1st) {
        HDLC *p = STAILQ_LAST(&hdlc->frag_head, hdlc, frag_ent);
        if (p && !p->fragment_bit)
            complete = 1;
    } else
        panic("HDLC_is_complete() применима только к одиночному пакету или "
            "первому пакету цепочки");
    return complete;
}


static char const *hdlc_framer_state_strmap[] = {
    MAPENTRY(HDLC_Initial),
    MAPENTRY(HDLC_FrameOpenFlag),
    MAPENTRY(HDLC_FrameFormat_1),
    MAPENTRY(HDLC_FrameFormat),
    MAPENTRY(HDLC_DA_1),
    MAPENTRY(HDLC_DA_2),
    MAPENTRY(HDLC_DA_3),
    MAPENTRY(HDLC_DA),
    MAPENTRY(HDLC_SA_1),
    MAPENTRY(HDLC_SA_2),
    MAPENTRY(HDLC_SA_3),
    MAPENTRY(HDLC_SA),
    MAPENTRY(HDLC_Control),
    MAPENTRY(HDLC_HCS_1),
    MAPENTRY(HDLC_HCS),
    MAPENTRY(HDLC_Payload_),
    MAPENTRY(HDLC_Payload),
    MAPENTRY(HDLC_FCS_1),
    MAPENTRY(HDLC_FCS),
    MAPENTRY(HDLC_Complete),
};
char const *HDLC_FRAMER_strstate(enum hdlc_framer_state state) {
    assert(state >= 0);
    assert(state < sizeof hdlc_framer_state_strmap /
                        sizeof hdlc_framer_state_strmap[0]);
    return hdlc_framer_state_strmap[state];
}

void HDLC_FRAMER_init(HDLC_FRAMER *framer) {
    framer->nref = 1;
    framer->state = HDLC_Initial;
    framer->hdlc = NULL;
}

void HDLC_FRAMER_fini(HDLC_FRAMER *framer) {
    assert(framer->nref == 1);
    if (framer->hdlc)
        HDLC_detach(framer->hdlc);
}

extern inline HDLC_FRAMER *HDLC_FRAMER_attach(HDLC_FRAMER *framer);
extern inline void HDLC_FRAMER_detach(HDLC_FRAMER *framer);
extern inline int HDLC_FRAMER_shared(HDLC_FRAMER *framer);
extern inline HDLC *HDLC_FRAMER_get_hdlc(HDLC_FRAMER *framer);

HDLC_FRAMER *HDLC_FRAMER_create() {
    HDLC_FRAMER *framer;

    framer = malloc(sizeof(HDLC_FRAMER));
    if (!framer)
        HDLC_FRAMER_init(framer);
    else
        elog2(errno, "malloc(%zu)", sizeof(HDLC_FRAMER));
    return framer;
}

void HDLC_FRAMER_reset(HDLC_FRAMER *framer) {
    assert(framer->nref > 0);
    if (framer->nref != 1)
        panic("Очистить HDLC_FRAMER можно только если на него никто кроме нас не ссылается.");
    framer->state = HDLC_Initial;
    if (framer->hdlc) {
        if (HDLC_shared(framer->hdlc)) {
            HDLC_detach(framer->hdlc);
            framer->hdlc = NULL;
        } else
            HDLC_reset(framer->hdlc);
    }
}

/* XXX: Сделать, чтобы чтение кадра не останавливалось на первой же ошибке,
 * чтобы следующее чтение кадра попадало на границу передачи фреймов. Либо
 * отдельную процедуру, которая будет искать конец проблемного фрейма и
 * вычитывать (убирать) его хвост из входного потока.
 */
int HDLC_FRAMER_update(HDLC_FRAMER *framer, IO *io) {
    HDLC *hdlc;

    hdlc = framer->hdlc;
    if (framer->state == HDLC_Complete) {
        if (hdlc) {
            if (HDLC_shared(hdlc)) {
                framer->hdlc = NULL;
                HDLC_detach(hdlc);
                hdlc = NULL;
            } else
                HDLC_reset(hdlc);
        }
        framer->state = HDLC_Initial;
    }
    if (framer->state == HDLC_Initial) {
        if (!hdlc) {
            hdlc = HDLC_create();
            if (!hdlc)
                egoto(E0, "HDLC_create() failed.");
            framer->hdlc = hdlc;
        }
    }
    while (1) {
        /* framer->state - это состояние чтения пакета, на который указывает hdlc */
        enum hdlc_framer_state state = framer->state;
        int c = IO_getc(io);
        if (c < 0) {
            if (!errno) {   /* [!] EOF определяется по errno 0. */
                if (state == HDLC_Initial)
                    break;
                assert(state != HDLC_Complete);
                egoto2_set(E0, EBADMSG, "Unexpected end of file: not enough "
                    "data to complete the HDLC frame.");
            } else {
                if (errno != EAGAIN && errno != EINTR)
                    elog2(errno, "IO_getc()");
                goto E0;
            }
        }
        c &= 0xff;
        log("0x%02x", c);

        if (!MBUF_len(&hdlc->frame)) {
            if (MBUF_resize(&hdlc->frame, 128))
                egoto(E0, "WARNING: Не получилось зарезервировать 128 байтов под фрейм hdlc.");
        }
        if (MBUF_addc(&hdlc->frame, c) < 0)
            egoto2(E0, errno, "MBUF_addc()");

        if (state == HDLC_Initial) {
            if (c == 0x7e)
                framer->state = HDLC_FrameOpenFlag;
            else {
                log("DEBUG: Ожидается начало hdlc-кадра - 0x7e, но прочитано - 0x%02x.", c);
                hdlc->frame.len--;  /* XXX */
            }

        } else if (state == HDLC_FrameOpenFlag) {
            if (c == 0x7e) {
                log("DEBUG: Игнорируем повторные байты 0x7e.");
                hdlc->frame.len--;  /* XXX */
                continue;
            }
            if ((c & 0xf0) != 0xa0)
                egoto2_set(E0, EINVAL, "Ожидается hdlc frame format 3: "
                    "(frame[1] & 0xf0) == 0xa0, но 0x%02x != 0xa0", c & 0xf0);

            hdlc->fragment_bit = ((c >> 3) & 1);
            hdlc->length = ((c & 0x07) << 8);
            framer->state = HDLC_FrameFormat_1;
            log("  [hdlc] Frame Type 3");
            log("  [hdlc] S (fragment_bit): %d", hdlc->fragment_bit);

        } else if (state == HDLC_FrameFormat_1) {
            hdlc->length |= c;
            framer->state = HDLC_FrameFormat;
            log("  [hdlc] frame length: %d", hdlc->length);

        } else if (state == HDLC_FrameFormat) {
            hdlc->DA.upper = (c >> 1);
            hdlc->DA.lower = 0;
            hdlc->DA.ulen = 1;
            if (c & 1) {
                /* однобайтовый формат DA (ulen=1, llen=0) */
                hdlc->DA.llen = 0;
                log("  [hdlc] Upper DA: [%u] %u", hdlc->DA.ulen, hdlc->DA.upper);
                log("  [hdlc] Lower DA: [%u] %u (не используется)",
                    hdlc->DA.llen, hdlc->DA.lower);
                framer->state = HDLC_DA;
            } else {
                /* многобайтовый DA */
                framer->state = HDLC_DA_1;
            }

        } else if (state == HDLC_DA_1) {
            if (c & 1) {
                /* двубайтовый формат upper+lower (ulen=1, llen=1) */
                hdlc->DA.lower = (c >> 1);
                hdlc->DA.llen = 1;
                log("  [hdlc] Upper DA: [%u] %u", hdlc->DA.ulen, hdlc->DA.upper);
                log("  [hdlc] Lower DA: [%u] %u", hdlc->DA.llen, hdlc->DA.lower);
                framer->state = HDLC_DA;
            } else {
                /* четырёхбайтовый формат: второй байт Upper (ulen=2, llen=2) */
                hdlc->DA.upper = ((hdlc->DA.upper << 7) | (c >> 1));
                hdlc->DA.ulen = 2;
                hdlc->DA.llen = 2;
                log("  [hdlc] Upper DA: [%u] %u", hdlc->DA.ulen, hdlc->DA.upper);
                framer->state = HDLC_DA_2;
            }

        } else if (state == HDLC_DA_2) {
            if (c & 1)
                egoto2_set(E0, EINVAL, "hdlc адрес не может заканчиваться "
                    "на третьем байте (т.е. младший бит в третьем байте не "
                    "может быть 1).");
            hdlc->DA.lower = (c >> 1);
            framer->state = HDLC_DA_3;

        } else if (state == HDLC_DA_3) {
            if ((c & 1) == 0)
                egoto2_set(E0, EINVAL, "hdlc адрес не может быть длиннее "
                    "четырех байтов (т.е. младший бит в четвертом байте не "
                    "должен быть 0).");
            hdlc->DA.lower = ((hdlc->DA.lower << 7) | (c >> 1));
            log("  [hdlc] Lower DA: [%u] %u", hdlc->DA.llen, hdlc->DA.lower);
            framer->state = HDLC_DA;

        } else if (state == HDLC_DA) {
            hdlc->SA.upper = (c >> 1);
            hdlc->SA.lower = 0;
            hdlc->SA.ulen = 1;
            if (c & 1) {
                /* однобайтовый формат SA (ulen=1, llen=0) */
                hdlc->SA.llen = 0;
                log("  [hdlc] Upper SA: [%u] %u", hdlc->SA.ulen, hdlc->SA.upper);
                log("  [hdlc] Lower SA: [%u] %u (не используется)",
                    hdlc->SA.llen, hdlc->SA.lower);
                framer->state = HDLC_SA;
            } else {
                /* многобайтовый SA */
                framer->state = HDLC_SA_1;
            }

        } else if (state == HDLC_SA_1) {
            if (c & 1) {
                /* двубайтовый формат upper+lower (ulen=1, llen=1) */
                hdlc->SA.lower = (c >> 1);
                hdlc->SA.llen = 1;
                log("  [hdlc] Upper SA: [%u] %u", hdlc->SA.ulen, hdlc->SA.upper);
                log("  [hdlc] Lower SA: [%u] %u", hdlc->SA.llen, hdlc->SA.lower);
                framer->state = HDLC_SA;
            } else {
                /* четырёхбайтовый формат: второй байт Upper (ulen=2, llen=2) */
                hdlc->SA.upper = ((hdlc->SA.upper << 7) | (c >> 1));
                hdlc->SA.ulen = 2;
                hdlc->SA.llen = 2;
                log("  [hdlc] Upper SA: [%u] %u", hdlc->SA.ulen, hdlc->SA.upper);
                framer->state = HDLC_SA_2;
            }

        } else if (state == HDLC_SA_2) {
            if (c & 1)
                egoto2_set(E0, EINVAL, "hdlc адрес не может заканчиваться "
                    "на третьем байте (т.е. младший бит в третьем байте не "
                    "может быть 1).");
            hdlc->SA.lower = (c >> 1);
            framer->state = HDLC_SA_3;

        } else if (state == HDLC_SA_3) {
            if ((c & 1) == 0)
                egoto2_set(E0, EINVAL, "hdlc адрес не может быть длиннее "
                    "четырех байтов (т.е. младший бит в четвертом байте не "
                    "должен быть 0).");
            hdlc->SA.lower = ((hdlc->SA.lower << 7) | (c >> 1));
            log("  [hdlc] Lower SA: [%u] %u", hdlc->SA.llen, hdlc->SA.lower);
            framer->state = HDLC_SA;

        } else if (state == HDLC_SA) {
            int pf = (c >> 4) & 1U;
            switch (c & 3U) {
                case 1:
                    hdlc->control.s.type = HDLC_S;
                    hdlc->control.s.cmd = c & 0x0fU;
                    hdlc->control.s.nr = (c >> 5) & 0x07U;
                    hdlc->control.s.pf = pf;
                    log("  [hdlc] control -> {type = %s, cmd = %s, N(R) = %"
                        PRIi16 ", P/F = %" PRIu8 "}"
                        , HDLC_strtype(hdlc->control.s.type)
                        , HDLC_S_strcmd(hdlc->control.s.cmd)
                        , hdlc->control.s.nr
                        , hdlc->control.s.pf
                    );
                    break;
                case 3:
                    hdlc->control.u.type = HDLC_U;
                    hdlc->control.u.cmd = c & 0xefU;
                    hdlc->control.u.pf = pf;
                    log("  [hdlc] control -> {type = %s, cmd = %s, P/F = %" PRIu8 "}"
                        , HDLC_strtype(hdlc->control.u.type)
                        , HDLC_U_strcmd(hdlc->control.u.cmd)
                        , hdlc->control.u.pf
                    );
                    break;
                default:
                    hdlc->control.i.type = HDLC_I;
                    hdlc->control.i.ns = (c >> 1) & 0x07U;
                    hdlc->control.i.nr = (c >> 5) & 0x07U;
                    hdlc->control.i.pf = pf;
                    log("  [hdlc] control -> {type = %s, N(R) = %"
                        PRIi16 ", N(S) = %" PRIi16 ", P/F = %" PRIu8 "}"
                        , HDLC_strtype(hdlc->control.i.type)
                        , hdlc->control.i.nr
                        , hdlc->control.i.ns
                        , hdlc->control.i.pf
                    );
            }
            framer->state = HDLC_Control;

        } else if (state == HDLC_Control) {
            framer->state = HDLC_HCS_1;

        } else if (state == HDLC_HCS_1) {
            hdlc->payload_offset = MBUF_len(&hdlc->frame);
            uint16_t cksum_orig =
                MBUF_data(&hdlc->frame)[hdlc->frame.len - 2] + 
                MBUF_data(&hdlc->frame)[hdlc->frame.len - 1] * 256U;
            uint16_t cksum_calc = crc16(
                MBUF_data(&hdlc->frame) + 1,
                hdlc->payload_offset - 2 /* hcs */ - 1 /* open flag 0x7e */
            );
            if (cksum_orig != cksum_calc)
                egoto2_set(E0, EBADMSG, "Bad check sum (hdlc hcs)");
            log("  [hdlc] hcs/fcs: cksum is ok");
            
            /* [!] Длина в пакете не считает первый и последний 0x7e.
             * [!] Пакет может не содержать payload-а. В этом случае поле hcs не используется.
             */
            hdlc->payload_len = hdlc->length - (hdlc->payload_offset - 1);
            log("  [hdlc] payload_offset = %hd, payload_len = %hd", hdlc->payload_offset, hdlc->payload_len);

            if (!hdlc->payload_len)
                ;
            else if (hdlc->payload_len > 2)
                hdlc->payload_len -= 2;
            else
                egoto2_set(E0, EBADMSG, "Длина полезной нагрузки не может "
                    "быть меньше 2 (какая-то ошибка кодирования) и не должна "
                    "быть равной 2 (пустое информационное поле, где есть обе "
                    "конрольные суммы подряд - hcs и fcs).");
            framer->state = hdlc->payload_len ? HDLC_HCS : HDLC_FCS;

        } else if (state == HDLC_HCS) {
            framer->state = hdlc->payload_len == 1 ? HDLC_Payload : HDLC_Payload_;

        } else if (state == HDLC_Payload_) {
            assert(hdlc->payload_len);
            assert(MBUF_len(&hdlc->frame) <= 1 + hdlc->length - 2);
            if (MBUF_len(&hdlc->frame) == 1 + hdlc->length - 2)
                framer->state = HDLC_Payload;

        } else if (state == HDLC_Payload) {
            framer->state = HDLC_FCS_1;

        } else if (state == HDLC_FCS_1) {
            uint16_t cksum_orig =
                (uint8_t)MBUF_data(&hdlc->frame)[hdlc->frame.len - 2] + 
                (uint8_t)MBUF_data(&hdlc->frame)[hdlc->frame.len - 1] * 256U;
            uint16_t cksum_calc = crc16(MBUF_data(&hdlc->frame) + 1, hdlc->length - 2);
            if (cksum_orig != cksum_calc)
                egoto2_set(E0, EBADMSG, "Ошибка контрольной суммы кадра FCS: "
                    "ожидалось 0x%04x, получено 0x%04x.", cksum_calc, cksum_orig);
            log("  [hdlc] fcs: cksum is ok.");
            framer->state = HDLC_FCS;

        } else if (state == HDLC_FCS) {
           if (c != 0x7e)
                egoto2_set(E0, EBADMSG, "Ожидается закрывающий флаг 0x7e, "
                    "но прочитано 0x%02x.", c);
            log("  [hdlc] Frame complete (len=%d, payload=%u)",
                hdlc->length, hdlc->payload_len);
            framer->state = HDLC_Complete;
            break;

        } else
            panic("Unhandled state: %s", HDLC_FRAMER_strstate(state));
            
        if (state != framer->state)
            log("  >>> %s -> %s", HDLC_FRAMER_strstate(state),
                HDLC_FRAMER_strstate(framer->state));
    }

    /* [9.3]
     *
     * *В поле "Адрес источника" не должны использоваться адреса No-station
     * и Broadcasting. Кадры и такими адресами считаются неправильными;
     *
     * Только кадры, передаваемые первичной станцией, могут содержать в поле
     * "Адрес назначения" адреса No-station и Broadcasting;
     *
     * *В информационных кадрах не должно быть широковещательных адресов;
     *
     * В кадрах с адресом назначения No-station и Broadcasting бит P/F
     * должен быть сброшен в О, то есть данный кадр должен быть командой;
     *
     * Адрес Calling используется для организации инициативных сообщений о
     * событиях от вторичной станции к первичной.
     */

    int rc;

    if (framer->state == HDLC_Initial)
        rc = 0;
    else if (framer->state == HDLC_Complete) {
        if (!hdlc->SA.upper)
            egoto2_set(E0, EBADMSG, "В поле 'Адрес источника' не должен "
                "использоваться адрес No-station (0x00/0x0000)");
        if (hdlc->control.type == HDLC_I)
            if (hdlc_is_bcast_addr(hdlc->DA.ulen, hdlc->DA.upper) ||
                    hdlc_is_bcast_addr(hdlc->DA.llen, hdlc->DA.lower) ||
                    hdlc_is_bcast_addr(hdlc->SA.ulen, hdlc->SA.upper) ||
                    hdlc_is_bcast_addr(hdlc->SA.llen, hdlc->SA.lower))
                egoto2_set(E0, EBADMSG, "В информационных кадрах не должно "
                    "быть широковещательных адресов");
        rc = 1;
    } else
        panic("Unexpected state after parser loop.");
    return rc;

E0: return -1;
}

int HDLC_parse_llc(HDLC *hdlc) {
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
    if (hdlc->control.type == HDLC_I || (hdlc->control.type == HDLC_U &&
             hdlc->control.u.cmd == HDLC_U_UI))
    {
        uint8_t llc_dsap, llc_ssap, llc_control;

        if (hdlc->payload_len < 3)
            eret2_set(-1, EBADMSG, "Недостаточно данных в пакете для "
                    "llc заголовка.\n");
        /* DSAP - Destination Link Service Access Point */
        if (p[0] != 0xe6)
            eret2_set(-1, EBADMSG, "Недопустимое значение "
                    "Destination LSAP: 0x%02x (Должно всегда быть "
                    "0xe6).", p[0]);
        llc_dsap = p[0];

        /* SSAP - Source Link Service Access Point */
        /* 0xe6 - request, 0xe7 - response */
        if (p[1] != 0xe6 && p[1] != 0xe7)
            eret2_set(-1, EBADMSG, "Недопустимое значение Source LSAP: "
                    "0x%02x (Должно быть 0xe6 или 0x7e).", p[0]);
        llc_ssap = p[1];

        if (p[2] != 0)
            eret2_set(-1, EBADMSG, "LLC Quality/Control байт всегда должен "
                    "быть 0, но получен 0x%02x.", p[2]);
        llc_control = p[2];

        hdlc->llc_dsap = llc_dsap;
        hdlc->llc_ssap = llc_ssap;
        hdlc->llc_control = llc_control;
    } else
        eret2_set(-1, EBADMSG, "В этом типе hdlc кадра не может быть "
                "заголовка llc.");
    return 0;
}

HDLC *HDLC_chain_get_last(HDLC *hdlc) {
    HDLC *last = NULL;
    if (hdlc->fragment_bit) {
        last = STAILQ_LAST(&hdlc->frag_head, hdlc, frag_ent);
        if (!last)
            last = hdlc;
    }
    return last;
}

int HDLC_chain_append(HDLC *chain, HDLC *frame) {
    HDLC *last = HDLC_chain_get_last(chain);
    if (!last)
        eret2_set(-1, EINVAL, "Нельзя добавить фрейм в цепочку, если "
            "целевой фрейм не фрагментирован (не является цепочкой)");
    if (!last->fragment_bit)
        eret2_set(-1, EINVAL, "Нельзя добавить фрейм в цепочку, если "
            "целевой фрейм уже полностью собран.");
    if (last->control.type != HDLC_I || frame->control.type != HDLC_I)
        eret2_set(-1, EINVAL, "Фрагментированными могут быть только "
            "i-фреймы.");
    if ((last->control.i.ns + 1) % 8 != frame->control.i.ns)
        eret2_set(-1, EINVAL, "Нарушение последовательности пакетов при "
            "сборке фрагментов цепочки.");
    STAILQ_INSERT_TAIL(&chain->frag_head, HDLC_attach(frame), frag_ent);
    return 0;
}


#define HDLC_XID_FORMAT_ID          0x81
#define HDLC_XID_GROUP_ID           0x80

enum hdlc_xid_tag {
    HDLC_XID_TAG_MAX_INFO_TX = 0x05,    // Maximum information field length
    HDLC_XID_TAG_MAX_INFO_RX = 0x06,    // Maximum information field length
    HDLC_XID_TAG_WIN_SIZE_TX = 0x07,    // Window size
    HDLC_XID_TAG_WIN_SIZE_RX = 0x08     // Window size
};
static char const *HDLC_XID_strtag(enum hdlc_xid_tag tag) {
    char const *s = NULL;
    switch (tag) {
        CASENTRY(s, HDLC_XID_TAG_MAX_INFO_TX)
        CASENTRY(s, HDLC_XID_TAG_MAX_INFO_RX)
        CASENTRY(s, HDLC_XID_TAG_WIN_SIZE_TX)
        CASENTRY(s, HDLC_XID_TAG_WIN_SIZE_RX)
        default:
            elog("Unknown HDLC SNRM XID TAG: 0x%02x", tag);
    }
    return s;
}

void HDLC_XID_PARAMS_update(HDLC_XID_PARAMS *self, HDLC_XID_PARAMS *peer) {
    if (self->max_info[0] > peer->max_info[1])
        self->max_info[0] = peer->max_info[1];
    if (self->max_info[1] > peer->max_info[0])
        self->max_info[1] = peer->max_info[0];
    if (self->win_size[0] > peer->win_size[1])
        self->win_size[0] = peer->win_size[1];
    if (self->win_size[1] > peer->win_size[0])
        self->win_size[1] = peer->win_size[0];
}

extern inline int p_getc(uint8_t const **p, size_t *len);

HDLC_XID_PARAMS *HDLC_XID_PARAMS_parse(HDLC_XID_PARAMS *xid_params, void const *payload, size_t payload_len) {
    uint8_t const *p;
    size_t xlen, hdr_len;
    enum { sInitial, sTag, sLen, sData_, sComplete } st;
    int skip_mode;
    uint8_t tag, len, n;
    long val;

    assert(xid_params);
    HDLC_XID_PARAMS_init(xid_params);
    if (!payload_len)
        return xid_params;
    assert(payload);
    if (payload_len < 3)
        eret2_set(NULL, EBADMSG, "Insufficient SNRM payload to parse XID.");
    p = payload;
    if (p[0] != HDLC_XID_FORMAT_ID || p[1] != HDLC_XID_GROUP_ID)
        eret2_set(NULL, EBADMSG, "Параметры должны начинаться с байтов "
            "0x%02x, 0x%02x, но получены 0x%00x, 0x%00x",
            HDLC_XID_FORMAT_ID, HDLC_XID_GROUP_ID, p[0], p[1]);
    if (p[2] == 0xff) {
        log("WARNING: Длина параметров должна бы быть закодирована одним "
            "байтом.");
        if (payload_len < 5)
            eret2_set(NULL, EBADMSG, "Недостаточно данных для двубайтового "
                "кодирования длины параметров.");
        xlen = ((uint16_t)p[3] << 8) | p[4];
        hdr_len = 5;
    } else {
        xlen = p[2];
        hdr_len = 3;
    }
    if (hdr_len + xlen > payload_len)
        eret2_set(NULL, EBADMSG, "Заявленная длина XID (%zu) превышает "
            "размер пакета (%zu).", hdr_len + xlen, payload_len);
    p += hdr_len;
    st = sInitial;
    skip_mode = 0;
    while (1) {
        int c = p_getc(&p, &xlen);
        if (c < 0) {
            if (st != sInitial)
                eret2_set(NULL, EBADMSG, "Неожиданный конец блока XID внутри параметра.");
            break;
        }
        c &= 0xff;
        if (st == sInitial) {
            if (c != HDLC_XID_TAG_MAX_INFO_TX &&
                    c != HDLC_XID_TAG_MAX_INFO_RX &&
                    c != HDLC_XID_TAG_WIN_SIZE_TX &&
                    c != HDLC_XID_TAG_WIN_SIZE_RX)
            {
                skip_mode = 1;
                log("WARNING: Unknown xid tag: 0x%02x", c);
            }
            tag = c;
            st = sTag;
            continue;
        } else if (st == sTag) {
            len = n = c;
            if (tag == HDLC_XID_TAG_MAX_INFO_TX || tag == HDLC_XID_TAG_MAX_INFO_RX) {
                if (len < 1 || len > 2) {
                    log("Для %s (0x%02x) длина должна быть 1 или 2, но "
                        "получено %u.", HDLC_XID_strtag(tag), tag, len);
                    skip_mode = 1;
                }
            } else if (tag == HDLC_XID_TAG_WIN_SIZE_TX || tag == HDLC_XID_TAG_WIN_SIZE_RX) {
                if (len < 1 || len > 4) {
                    log("Для %s (0x%02x) длина должна быть от 1 до 4, но "
                        "получено %u.", HDLC_XID_strtag(tag), tag, len);
                    skip_mode = 1;
                }
            }
            st = sLen;
            if (n)
                continue;
            st = sComplete;
        } else if (st == sLen) {
            if (!skip_mode)
                val = c;
            if (--n) {
                st = sData_;
                continue;
            }
            st = sComplete;
        } else if (st == sData_) {
            if (!skip_mode)
                val = (val << 8) | c;
            if (--n) {
                st = sData_;
                continue;
            }
            st = sComplete;
        }
        assert(st == sComplete);
        if (!skip_mode) {
            if (tag == HDLC_XID_TAG_MAX_INFO_TX) {
                if (len) {
                    if (val < 128) {
                        elog("Размер %s - %ld (не может быть меньше 128).", HDLC_XID_strtag(tag), val);
                        val = 128;
                    } else if (val > 2030) {
                        elog("Размер %s - %ld (не может быть больше 2030).", HDLC_XID_strtag(tag), val);
                        val = 2030;
                    }
                    xid_params->max_info[0] = val;
                }
            } else if (tag == HDLC_XID_TAG_MAX_INFO_RX) {
                if (len) {
                    if (val < 128) {
                        elog("Размер %s - %ld (не может быть меньше 128).", HDLC_XID_strtag(tag), val);
                        val = 128;
                    } else if (val > 2030) {
                        elog("Размер %s - %ld (не может быть больше 2030).", HDLC_XID_strtag(tag), val);
                        val = 2030;
                    }
                    xid_params->max_info[1] = val;
                }
            } else if (tag == HDLC_XID_TAG_WIN_SIZE_TX) {
                if (len) {
                    if (val < 1) {
                        elog("Размер %s - %ld (не может быть меньше 1).", HDLC_XID_strtag(tag), val);
                        val = 1;
                    } else if (val > 7) {
                        elog("Размер %s - %ld (не может быть больше 7).", HDLC_XID_strtag(tag), val);
                        val = 7;
                    }
                    xid_params->win_size[0] = val;
                }
            } else if (tag == HDLC_XID_TAG_WIN_SIZE_RX) {
                if (len) {
                    if (val < 1) {
                        elog("Размер %s - %ld (не может быть меньше 1).", HDLC_XID_strtag(tag), val);
                        val = 1;
                    } else if (val > 7) {
                        elog("Размер %s - %ld (не может быть больше 7).", HDLC_XID_strtag(tag), val);
                        val = 7;
                    }
                    xid_params->win_size[1] = val;
                }
            }
        }
        st = sInitial;
        skip_mode = 0;
    }
    return xid_params;
}



void HDLC_SESS_init(HDLC_SESS *sess, enum hdlc_sess_mode mode,
        hdlc_addr_t client, hdlc_addr_t server)
{
    sess->nref = 1;
    sess->client = client;
    sess->server = server;
    switch (mode) {
        case HDLC_MONITOR:
            sess->m.vs[0] = sess->m.vs[1] = 0;
            sess->m.vr[0] = sess->m.vr[1] = 0;
            STAILQ_INIT(&sess->m.hdlc_head[0]);
            STAILQ_INIT(&sess->m.hdlc_head[1]);
            break;
        case HDLC_CLIENT:
            sess->c.va = sess->c.vs = sess->c.vr = 0;
            break;
        case HDLC_SERVER:
            sess->s.va = sess->s.vs = sess->s.vr = 0;
            break;
    }
    HDLC_XID_PARAMS_init(&sess->xid_params);
    sess->mode = mode;
    sess->state = HDLC_DISCONNECTED;
}

void HDLC_SESS_fini(HDLC_SESS *sess) {
    assert(sess);
    assert(sess->nref == 1);
    switch (sess->mode) {
        case HDLC_MONITOR:
            for (int i = 0; i < sizeof sess->m.hdlc_head/sizeof sess->m.hdlc_head[0]; i++) {
                HDLC *p = STAILQ_FIRST(sess->m.hdlc_head + i);
                while (p) {
                    HDLC *q = STAILQ_NEXT(p, ent);
                    HDLC_detach(p);
                    p = q;
                }
            }
            break;
        case HDLC_CLIENT:
            break;
        case HDLC_SERVER:
            break;
    }

}

HDLC_SESS *   HDLC_SESS_create(enum hdlc_sess_mode mode,
        hdlc_addr_t client, hdlc_addr_t server)
{
    HDLC_SESS *sess;

    sess = malloc(sizeof *sess);
    if (sess)
        HDLC_SESS_init(sess, mode, client, server);
    else
        elog2(errno, "malloc()");
    return sess;
}

extern inline HDLC_SESS *   HDLC_SESS_attach(HDLC_SESS *sess);
extern inline void          HDLC_SESS_detach(HDLC_SESS *sess);

extern inline void HDLC_SESS_AUTOPTR_cleanup(HDLC_SESS **sess);
extern inline void HDLC_SESS_AUTOADDR_cleanup(HDLC_SESS (*sess)[1]);


#define HDLC_C2S    0
#define HDLC_S2C    1

int HDLC_get_frame_path(HDLC *hdlc, HDLC_SESS *sess) {
    if (hdlc_addr_eq(sess->client, hdlc->SA) && hdlc_addr_eq(sess->server, hdlc->DA))
        return HDLC_C2S;
    else if (hdlc_addr_eq(sess->client, hdlc->DA) && hdlc_addr_eq(sess->server, hdlc->SA))
        return HDLC_S2C;
    eret2_set(-1, EINVAL, "Пакет hdlc не попадает в сессию.");
}

#if 0
    /* Сколько кадров уже отправлено и висит без подтверждения (0..7) */
    uint8_t unacked = (vs - va) & 0x07;
    if (unacked > win_size_tx)
        eret2_set(-1, EBAGMSG, "В буфере не может быть %u кадров (больше, "
            "чем %u (win_size_tx).", unacked, win_size_tx);
    /* Смещение пришедшего ns относительно самого старого "
     * "неподтвержденного (va).
     */
    uint8_t offset = (ns - va) & 0x07;
    /* Индекс кадра внутри окна (0 .. win_size_tx - 1)? */
    if (offset >= win_size_tx)
        eret2_set(-1, EBADMSG, "offset=%u: Выход за предел согласованного "
            "окна %u (win_size_tx).", offset, win_size_tx); 
    /* ns может быть либо очередным новым кадром (offset == unacked),
     * либо повторной передачей уже отправленного (offset < unacked)
    if (offset > unacked)
        eret2_set(-1, EBADMSG, "offset=%u: Выход за предел согласованного "
            "окна %u (win_size_tx).", offset, win_size_tx); 
    return 0;
#endif


#if 0
int HDLC_SESS_frame_in_win_tx(HDLC_SESS *sess, HDLC *hdlc) {
    int a, b;

    switch (hdlc->control.type) {
        case HDLC_I:
            b = sess->vs;
            a = b - sess.xid_params.win_size_tx;
            n = hdlc->control.i.ns;
            return ((a < n && n <= b) || (a + WIN_SIZE_MAX < n && n <= b + WIN_SIZE_MAX));

        case HDLC_S:
            if (hdlc->control.s.cmd == HDLC_S_RR) {
            } else if (hdlc->control.s.cmd == HDLC_S_RNR) {
            } else
                eret2_set(-1, EINVAL, "");
    }
    ns = 

    a = sess->control.i.ns - sess->xid_params.win_size_tx;
    b = sess->control.i.ns;

    b = ns;
    if ( < x && x <= b)
        return 1;
    a += 7;
    b += 7;
    ns - win_tx < x && x <= ns
    ns - win_rx + range < x && x <= ns + range
}

/* -1 - системная ошибка
 *  0 - кадр собрался
 *  1 - кадр не собирается, передан i-frame, который не может быть
 *      продолжением.
 */
int HDLC_SESS_reassemble(HDLC_SESS *sess, HDLC *hdlc, int frame_path) {
    HDLC *last;
    switch (sess->mode) {
        case HDLC_MONITOR:
            if (hdlc->control.type != HDLC_I)
                eret2_set(-1, EINVAL, "Фрагментированными могут быть только i-фреймы.");
            if (frame_path == HDLC_C2S) {
                sess_hdlc = STAILQ_LAST(&sess->m.hdlc[0], hdlc, ent);
                if (!sess_hdlc) {
                    if (hdlc->control.i.ns == sess->m.vs[0])
                        if (hdlc->llc_dsap == -1)
                            HDLC_llc_parse(hdlc)
                        STAILQ_INSERT_HEAD(sess->m.hdlc[0], hdlc, ent);
                    return 0;
                }

                assert(sess->m.hdlc_head[0]->control.type == HDLC_I);
                assert(sess->m.hdlc[0]->fragment_bit);
                assert(sess->m.hdlc[0]->fragment_1st);
                frag_last = STAILQ_LAST(&sess->m.hdlc[0]->frag_head, hdlc, frag_ent);
                if (!frag_last) {
                    frag_last = sess->m.hdlc[0];
                if (!frag_last->fragment_bit)
                    panic("В сессии остался собранный необработанный пакет.");
                if (hdlc->control.i.ns != sess->m.vs[0])
                    STAILQ_INSERT_TAIL(sess->);
                    egoto2_set(-1, EBADMSG, "");
            }
            break;
        case HDLC_CLIENT:
        case HDLC_SERVER:
            ...
    }
}
#endif


static void HDLC_SESS_monitor_clear_data(HDLC_SESS *sess) {
    for (int i = 0; i < 2; i++) {
        if (sess->m.hdlc_data[i]) {
            HDLC_detach(sess->m.hdlc_data[i]);
            sess->m.hdlc_data[i] = NULL;
        }
        if (sess->m.hdlc_cntl[i]) {
            HDLC_detach(sess->m.hdlc_cntl[i]);
            sess->m.hdlc_cntl[i] = NULL;
        }
    }
}
static void HDLC_SESS_monitor_reset_data(HDLC_SESS *sess) {
    HDLC_SESS_monitor_clear_data(sess);
    sess->m.seq[0] = sess->m.seq[1] = 0;
}
static void HDLC_SESS_monitor_set_disconnected(HDLC_SESS *sess) {
    HDLC_SESS_monitor_reset_data(sess);
    HDLC_XID_PARAMS_reset(&sess->xid_params);
    sess->m.state = HDLC_MONITOR_DISCONNECTED;
}

/* HDLC_SESS_update() - процедура обработки пакетов для соединения.
 *
 * -1  - системная ошибка.
 *  0  - никакой обработки не требуется.
 *  1  - в сессии лежит полностью собранный из фрагментов пакет, готовый к обработке,
 *       либо пакет, который в принципе не может быть фрагментированным.
 */
int HDLC_SESS_monitor_update(HDLC_SESS *sess, HDLC *hdlc, int frame_path) {
    assert(frame_path == 0 || frame_path == 1);
    assert(!sess->m.hdlc_data[0] || !HDLC_is_complete(sess->m.hdlc_data[0]));
    assert(!sess->m.hdlc_cntl[0]);
    assert(!sess->m.hdlc_data[1] || !HDLC_is_complete(sess->m.hdlc_data[1]));
    assert(!sess->m.hdlc_cntl[1]);

    if (hdlc->control.type == HDLC_U) {
        if (hdlc->control.u.cmd == HDLC_U_SNRM) {
            if (frame_path == S2C) {
                HDLC_SESS_monitor_set_disconnected(sess);
                eret2_set(-1, EPROTO, "SNRM может отправлять только "
                    "клиент (первичная станция)");
            }
            HDLC_SESS_monitor_reset_data(sess);
            if (HDLC_XID_PARAMS_parse(&sess->xid_params,
                    MBUF_data(&hdlc->frame) + hdlc->payload_offset,
                    hdlc->payload_len))
                eret(-1, "HDLC_XID_PARAMS_parse() failed.");
            sess->m.state = HDLC_MONITOR_CONNECTING;
            sess->m.hdlc_cntl[frame_path] = HDLC_attach(hdlc);
        } else if (hdlc->control.u.cmd == HDLC_U_UA) {
            if (frame_path == C2S) {
                HDLC_SESS_monitor_set_disconnected(sess);
                eret2_set(-1, EPROTO, "UA может отправлять только "
                    "сервер (вторичная станция)");
            }
            HDLC_SESS_monitor_reset_data(sess);
            if (sess->m.state == HDLC_MONITOR_DISCONNECTING) {
                HDLC_XID_PARAMS_init(&sess->xid_params);
                sess->m.state = HDLC_MONITOR_DISCONNECTED;
            } else {
                if (hdlc->payload_len > 0) {
                    HDLC_XID_PARAMS xid_params;
                    if (HDLC_XID_PARAMS_parse(&xid_params,
                            MBUF_data(&hdlc->frame) + hdlc->payload_offset,
                            hdlc->payload_len))
                        eret(-1, "HDLC_XID_PARAMS_parse() failed.");
                    sess->xid_params.max_info_tx = xid_params.max_info_rx;
                    sess->xid_params.max_info_rx = xid_params.max_info_tx;
                    sess->xid_params.win_size_tx = xid_params.win_size_rx;
                    sess->xid_params.win_size_rx = xid_params.win_size_tx;
                    sess->m.state = HDLC_MONITOR_CONNECTED;
                } else if (sess->m.state == HDLC_MONITOR_CONNECTING)
                    sess->m.state = HDLC_MONITOR_CONNECTED;
            }
            sess->m.hdlc_cntl[frame_path] = HDLC_attach(hdlc);
        } else if (hdlc->control.u.cmd == HDLC_U_DISC) {
            if (frame_path == S2C) {
                HDLC_SESS_monitor_set_disconnected(sess);
                eret2_set(-1, EPROTO, "DISC может отправлять только "
                    "клиент (первичная станция)");
            }
            HDLC_SESS_monitor_reset_data(sess);
            HDLC_XID_PARAMS_reset(&sess->xid_params);
            sess->m.state = HDLC_MONITOR_DISCONNECTING;
            sess->m.hdlc_cntl[frame_path] = HDLC_attach(hdlc);
        } else if (hdlc->control.u.cmd == HDLC_U_DM || hdlc->control.u.cmd == HDLC_U_FRMR) {
            if (frame_path == C2S) {
                HDLC_SESS_monitor_set_disconnected(sess);
                eret2_set(-1, EPROTO, "DM/FRMR может отправлять только "
                    "сервер (вторичная станция)");
            }
            HDLC_SESS_monitor_reset_data(sess);
            HDLC_XID_PARAMS_reset(&sess->xid_params);
            sess->m.state = HDLC_MONITOR_DISCONNECTED;
            sess->m.hdlc_cntl[frame_path] = HDLC_attach(hdlc);
        } else if (hdlc->control.u.cmd == HDLC_U_UI) {
            sess->m.hdlc_cntl[frame_path] = HDLC_attach(hdlc);
        } else
            eret2_set(-1, EPROTO, "Недопустимый в СПОДЭС тип U-frame.");
        return 1;
    }
    if (hdlc->control.type == HDLC_S) {
        if (hdlc->control.s.cmd == HDLC_S_RR || hdlc->control.s.cmd == HDLC_S_RNR) {
            if (sess->m.state == HDLC_MONITOR_CONNECTED)
                sess->m.seq[!frame_path] = hdlc->control.s.nr;
            sess->m.hdlc_cntl[frame_path] = HDLC_attach(hdlc);
        } else
            eret2_set(-1, EPROTO, "Недопустимый в СПОДЭС тип S-frame.");
        return 1;
    }
    assert(hdlc->control.type == HDLC_I);
    if (sess->m.state == HDLC_MONITOR_CONNECTED) {
        uint8_t win_s = sess->xid_params.win_size[frame_path];
        /* Шагов ВПЕРЕД от seq */
        uint8_t fwd_s = (hdlc->control.i.ns + 8 - sess->m.seq[frame_path]) % 8;
        /* Шагов НАЗАД от seq */
        uint8_t back_s = (sess->m.seq[frame_path] + 8 - hdlc->control.i.ns) % 8;

        if (fwd_s == 0) {
            /* Ожидаемый кадр (ns == seq) */
            sess->m.seq[frame_path] = (sess->m.seq[frame_path] + 1) % 8;
            if (!sess->m.hdlc_data[frame_path])
                sess->m.hdlc_data[frame_path] = HDLC_attach(hdlc);
            else {
                if (HDLC_chain_append(sess->m.hdlc_data[frame_path], hdlc))
                    eret(-1, "HDLC_chain_append() failed.");
            }
            retuirn HDLC_is_complete(sess->m.hdlc_data[frame_path]);
        } else if (back_s >= 1 && back_s <= win_s) {
            /* Дубликат принятых кадров в пределах окна */
            return 0;
        } else if (fwd_s >= 1 && fwd_s < win_s) {
            /* Внутриокновый забег вперед */
            return 0;
        } else {
            HDLC_SESS_monitor_set_disconnected(sess);
            eret2_set(-1, EINVAL, "Рассинхронизация (потеря куска сессии).");
        }
    }
    sess->m.seq[frame_path] = (hdlc->control.i.ns + 1) % 8;
    if (!sess->m.hdlc_data[frame_path])
        sess->m.hdlc_data[frame_path] = HDLC_attach(hdlc);
    else if (HDLC_chain_append(sess->m.hdlc_data[frame_path], hdlc)) {
        /* Если при подхвате «на лету» потерялся фрагмент цепочки — сбрасываем и начинаем с текущего */
        HDLC_detach(sess->m.hdlc_data[frame_path]);
        sess->m.hdlc_data[frame_path] = HDLC_attach(hdlc);
    }
    return HDLC_is_complete(sess->m.hdlc_data[frame_path]);
}

int HDLC_SESS_update(HDLC_SESS *sess, HDLC *hdlc) {
    int rc, frame_path;

    frame_path = HDLC_get_frame_path(hdlc, sess);
    if (frame_path < 0)
        return -1;
    switch (sess->mode) {
        case HDLC_MONITOR:
            return HDLC_SESS_monitor_update(sess, hdlc, frame_path);
        case HDLC_CLIENT:
        case HDLC_SERVER:
            eret2_set(-1, ENOSYS, "HDLC_SESS_update()");
    }
    __attribute__((unreachable));
}


extern inline void          HDLC_MUX_init(HDLC_MUX *mux);
extern inline void          HDLC_MUX_fini(HDLC_MUX *mux);
extern inline size_t        hdlc_mux_hash_index(hdlc_addr_t a, hdlc_addr_t b);
extern inline HDLC_SESS *   HDLC_MUX_get_sess(HDLC_MUX *mux, hdlc_addr_t a, hdlc_addr_t b);
extern inline void          HDLC_MUX_set_sess(HDLC_MUX *mux, HDLC_SESS *sess);



void hdlc_addr_dump(hdlc_addr_t const *a, FILE *fp, int lvl) {
    fprintf(fp,
        "(hdlc_addr_t) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*supper = (uint16_t) %u,\n"
        "%*slower = (uint16_t) %u,\n"
        "%*sulen = (uint8_t) %u,\n"
        "%*sllen = (uint8_t) %u,\n"
        "%*s}"
        , (int)(2 * sizeof(void *)), (uintptr_t)a
        , (lvl+1) * DUMP_LVL_SHIFT, "", a->upper
        , (lvl+1) * DUMP_LVL_SHIFT, "", a->lower
        , (lvl+1) * DUMP_LVL_SHIFT, "", a->ulen
        , (lvl+1) * DUMP_LVL_SHIFT, "", a->llen
        , lvl * DUMP_LVL_SHIFT, ""
    );
}

void hdlc_control_i_dump(struct hdlc_control_i const *ci, FILE *fp, int lvl) {
    fprintf(fp,
        "(struct hdlc_control_i) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*stype = (enum hdlc_type) %s(%d),\n"
        "%*sns = (uint8_t) %d,\n"
        "%*snr = (uint8_t) %d,\n"
        "%*spf = (uint8_t) %d,\n"
        "%*s}"
        , (int)(2 * sizeof(void *)), (uintptr_t)ci
        , (lvl+1) * DUMP_LVL_SHIFT, "", HDLC_strtype(ci->type), ci->type
        , (lvl+1) * DUMP_LVL_SHIFT, "", ci->ns
        , (lvl+1) * DUMP_LVL_SHIFT, "", ci->nr
        , (lvl+1) * DUMP_LVL_SHIFT, "", ci->pf
        , lvl * DUMP_LVL_SHIFT, ""
    );
}

void hdlc_control_s_dump(struct hdlc_control_s const *cs, FILE *fp, int lvl) {
    fprintf(fp,
        "(struct hdlc_control_s) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*stype = (enum hdlc_type) %s(%d),\n"
        "%*scmd = (enum hdlc_s_cmd) %s(%d),\n"
        "%*snr = (uint8_t) %d,\n"
        "%*spf = (uint8_t) %d,\n"
        "%*s}"
        , (int)(2 * sizeof(void *)), (uintptr_t)cs
        , (lvl+1) * DUMP_LVL_SHIFT, "", HDLC_strtype(cs->type), cs->type
        , (lvl+1) * DUMP_LVL_SHIFT, "", HDLC_S_strcmd(cs->cmd), cs->cmd
        , (lvl+1) * DUMP_LVL_SHIFT, "", cs->nr
        , (lvl+1) * DUMP_LVL_SHIFT, "", cs->pf
        , lvl * DUMP_LVL_SHIFT, ""
    );
}

void hdlc_control_u_dump(struct hdlc_control_u const *cu, FILE *fp, int lvl) {
    fprintf(fp,
        "(struct hdlc_control_u) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*stype = (enum hdlc_type) %s(%d),\n"
        "%*scmd = (enum hdlc_u_cmd) %s(%d),\n"
        "%*spf = (uint8_t) %d,\n"
        "%*s}"
        , (int)(2 * sizeof(void *)), (uintptr_t)cu
        , (lvl+1) * DUMP_LVL_SHIFT, "", HDLC_strtype(cu->type), cu->type
        , (lvl+1) * DUMP_LVL_SHIFT, "", HDLC_U_strcmd(cu->cmd), cu->cmd
        , (lvl+1) * DUMP_LVL_SHIFT, "", cu->pf
        , lvl * DUMP_LVL_SHIFT, ""
    );
}

void hdlc_control_dump(union hdlc_control const *control, FILE *fp, int lvl) {
    fprintf(fp,
        "(union hdlc_control) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*stype = (enum hdlc_type) %s(%d)"
        , (int)(2 * sizeof(void *)), (uintptr_t)control
        , (lvl+1) * DUMP_LVL_SHIFT, "", HDLC_strtype(control->type), control->type
    );
    switch (control->type) {
        case HDLC_I:
            fprintf(fp, ",\n"
                "%*si = "
                , (lvl+1) * DUMP_LVL_SHIFT, ""
            );
            hdlc_control_i_dump(&control->i, fp, lvl+1);
            break;
        case HDLC_S:
            fprintf(fp, ",\n"
                "%*ss = "
                , (lvl+1) * DUMP_LVL_SHIFT, ""
            );
            hdlc_control_s_dump(&control->s, fp, lvl+1);
            break;
        case HDLC_U:
            fprintf(fp, ",\n"
                "%*su = "
                , (lvl+1) * DUMP_LVL_SHIFT, ""
            );
            hdlc_control_u_dump(&control->u, fp, lvl+1);
            break;
        default:
            ;
    }
    fprintf(fp, ",\n"
        "%*s}"
        , lvl * DUMP_LVL_SHIFT, ""
    );
}

void HDLC_dump(HDLC const *hdlc, FILE *fp, int lvl) {
    fprintf(fp,
        "(HDLC) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*snref = (int) %d,\n"
        "%*sframe = "
        , (int)(2 * sizeof(void *)), (uintptr_t)hdlc
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->nref
        , (lvl+1) * DUMP_LVL_SHIFT, ""
    );
    MBUF_dump(&hdlc->frame, fp, lvl+1);
    fprintf(fp, ",\n"
        "%*slength = (int16_t) %u, /* 11 bits */\n"
        "%*sDA = "
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->length
        , (lvl+1) * DUMP_LVL_SHIFT, ""
    );
    hdlc_addr_dump(&hdlc->DA, fp, lvl+1);
    fprintf(fp, ",\n"
        "%*sSA = "
        , (lvl+1) * DUMP_LVL_SHIFT, ""
    );
    hdlc_addr_dump(&hdlc->SA, fp, lvl+1);
    fprintf(fp, ",\n"
        "%*sfragment_bit = (unsigned :1) %u,\n"
        "%*sfragment_1st = (unsigned :1) %u,\n"
        "%*scontrol = "
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->fragment_bit
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->fragment_1st
        , (lvl+1) * DUMP_LVL_SHIFT, ""
    );
    hdlc_control_dump(&hdlc->control, fp, lvl+1);
    fprintf(fp, ",\n"
        "%*spayload_offset = (int16_t) %d,\n"
        "%*spayload_len = (int16_t) %d,\n"
        "%*sllc_dsap = (int16_t) %d,\n"
        "%*sllc_ssap = (int16_t) %d,\n"
        "%*sllc_control = (int16_t) %d,\n"
        "%*s...\n"
        "%*s}"
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->payload_offset
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->payload_len
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->llc_dsap
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->llc_ssap
        , (lvl+1) * DUMP_LVL_SHIFT, "", hdlc->llc_control
        , (lvl+1) * DUMP_LVL_SHIFT, ""
        , lvl * DUMP_LVL_SHIFT, ""
    );
}

void HDLC_XID_PARAMS_dump(HDLC_XID_PARAMS const *xid_params, FILE *fp, int lvl) {
    fprintf(fp,
        "(HDLC_XID_PARAMS) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*smax_info_tx = (uint16_t)%u\n"
        "%*smax_info_rx = (uint16_t)%u\n"
        "%*swin_size_tx = (uint8_t)%u\n"
        "%*swin_size_rx = (uint8_t)%u\n"
        "%*s}"
        , (int)(2 * sizeof(void *)), (uintptr_t)xid_params
        , (lvl+1) * DUMP_LVL_SHIFT, "", xid_params->max_info_tx
        , (lvl+1) * DUMP_LVL_SHIFT, "", xid_params->max_info_rx
        , (lvl+1) * DUMP_LVL_SHIFT, "", xid_params->win_size_tx
        , (lvl+1) * DUMP_LVL_SHIFT, "", xid_params->win_size_rx
        , lvl * DUMP_LVL_SHIFT, ""
    );
}

void HDLC_SESS_dump(HDLC_SESS const *sess, FILE *fp, int lvl) {
    fprintf(fp,
        "(HDLC_SESS) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*snref = (int) %d,\n"
        "%*sclient = "
        , (int)(2 * sizeof(void *)), (uintptr_t)sess
        , (lvl+1) * DUMP_LVL_SHIFT, "", sess->nref
        , (lvl+1) * DUMP_LVL_SHIFT, ""
    );
    hdlc_addr_dump(&sess->client, fp, lvl+1);
    fprintf(fp, ",\n"
        "%*sserver = "
        , (lvl+1) * DUMP_LVL_SHIFT, ""
    );
    hdlc_addr_dump(&sess->server, fp, lvl+1);
    switch (sess->mode) {
        case HDLC_MONITOR:
            fprintf(fp, ",\n"
                "%*sm.vs[] = (int8_t [2]) {%d, %d},\n"
                "%*sm.vr[] = (int8_t [2]) {%d, %d},\n"
                , (lvl+1) * DUMP_LVL_SHIFT, "", sess->m.vs[0], sess->m.vs[1]
                , (lvl+1) * DUMP_LVL_SHIFT, "", sess->m.vr[0], sess->m.vr[1]
            );
            break;
        case HDLC_CLIENT:
        case HDLC_SERVER:
            /* XXX: не реализовано */
            break;
    }
    fprintf(fp,
        "%*sxid_params = "
        , (lvl+1) * DUMP_LVL_SHIFT, ""
    );
    HDLC_XID_PARAMS_dump(&sess->xid_params, fp, lvl+1);
    fprintf(fp, ",\n"
        "%*smode = (enum hdlc_sess_mode) %d,\n"
        "%*sstate = (enum hdlc_sess_state) %d,\n"
        "%*s}"
        , (lvl+1) * DUMP_LVL_SHIFT, "", sess->mode
        , (lvl+1) * DUMP_LVL_SHIFT, "", sess->state
        , lvl * DUMP_LVL_SHIFT, ""
    );
}
