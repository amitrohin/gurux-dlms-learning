// vi: ts=4:sts=4:sw=4:et:noai:nosi:nu:syn=off

#include <stddef.h>
#include <inttypes.h>

#include "foo.h"
#include "mbuf.h"

extern inline void MBUF_init(MBUF *mb);
extern inline void MBUF_init2(MBUF *mb, unsigned int flags, size_t cap,
                        size_t limit_min, size_t limit_max, size_t len,
                        void *buf);
extern inline void MBUF_init_static(MBUF *mb, void *static_buf,
                        size_t static_cap);
extern inline void MBUF_init_inline(MBUF *mb, size_t cap);
extern inline void MBUF_fini(MBUF *mb);
extern inline MBUF *MBUF_attach(MBUF *mb);
extern inline void MBUF_detach(MBUF *mb);

MBUF *MBUF_create(size_t size) {
    MBUF *mb = malloc(sizeof(MBUF));
    if (mb) {
        MBUF_init(mb);
        if (MBUF_resize(mb, size)) {
            elog("MBUF_resize() failed.");
            MBUF_fini(mb);
            free(mb);
            mb = NULL;
        }
    } else
        elog2(errno, "malloc(%zu)", sizeof(MBUF));
    return mb;
}

MBUF *MBUF_create2(size_t size, size_t limit_min, size_t limit_max) {
    MBUF *mb = malloc(sizeof(MBUF));
    if (mb) {
        MBUF_init2(mb, 0, 0, limit_min, limit_max, 0, NULL);
        if (MBUF_resize(mb, size)) {
            elog("MBUF_resize() failed.");
            MBUF_fini(mb);
            free(mb);
            mb = NULL;
        }
    } else
        elog2(errno, "malloc(%zu)", sizeof(MBUF));
    return mb;
}

MBUF *MBUF_create_static(void *static_buf, size_t static_cap) {
    MBUF *mb = malloc(sizeof(MBUF));
    if (mb)
        MBUF_init_static(mb, static_buf, static_cap);
    else
        elog2(errno, "malloc(%zu)", sizeof(MBUF));
    return mb;
}

MBUF *MBUF_create_inline(size_t inline_cap) {
    size_t n = offsetof(MBUF, inline_buf) + inline_cap;
    MBUF *mb = malloc(n);
    if (mb)
        MBUF_init_inline(mb, inline_cap);
    else
        elog2(errno, "malloc(%zu)", n);
    return mb;
}

int MBUF_resize(MBUF *mb, size_t size) {
    void *p;
    size_t cap;

    assert(
        !(mb->flags & MBUF_INLINEBUF) || (
            (mb->flags & (MBUF_NOTOUCHBUF | MBUF_NOFREEBUF)) ==
                         (MBUF_NOTOUCHBUF | MBUF_NOFREEBUF)
        )
    );

    if (!size) {
        mb->len = 0;
        size = mb->limit_min;
        if (!size) {
            if (!(mb->flags & MBUF_NOTOUCHBUF)) {
                mb->cap = 0;
                if (!(mb->flags & MBUF_NOFREEBUF)) {
                    free(mb->buf);
                    mb->buf = NULL;
                }
            }
            return 0;
        }
    }
    if (mb->limit_min && size < mb->limit_min)
        size = mb->limit_min;
    if (mb->limit_max && size > mb->limit_max)
        eret2_set(-1, EINVAL, "Превышен лимит на размер буфера %zu > %zu.",
            size, mb->limit_max);
    if (mb->flags & MBUF_NOTOUCHBUF) {
        if (size > mb->cap)
            eret2_set(-1, EINVAL, "Попытка увеличить буфер, который не "
                "предполагает изменения размера %zu -> %zu.",
                mb->cap, size);
        if (mb->len > size)
            mb->len = size;
        return 0;
    }
    cap = (size & (size - 1)) ? zu_nextpow2(size) : size;
    if (mb->limit_max && cap > mb->limit_max)
        cap = mb->limit_max;
    assert(cap != 0);
    if (cap != mb->cap) {
        p = realloc(mb->buf, cap);
        if (!p)
            eret2(-1, errno, "realloc(): %zu bytes\n", cap);
        mb->cap = cap;
        if (mb->len > cap)
            mb->len = cap;
        mb->buf = p;
    }
    return 0;
}

extern inline int MBUF_reserve(MBUF *mb, size_t size);
extern inline void MBUF_reset(MBUF *mb);
extern inline size_t MBUF_len(MBUF const *mb);

int MBUF_addc(MBUF *mb, int c) {
    if (mb->len == mb->cap) {
        if (MBUF_resize(mb, mb->len + 1))
            return -1;
    }
    MBUF_data(mb)[mb->len++] = c;
    return 0;
}

int MBUF_add(MBUF *mb, void const *buf, size_t n) {
    size_t len = mb->len + n;
    if (len > mb->cap) {
        if (MBUF_resize(mb, len))
            return -1;
    }
    memcpy(MBUF_data(mb) + mb->len, buf, n);
    mb->len = len;
    return 0;
}

void MBUF_dump(MBUF const *mb, FILE *fp, int lvl) {
    fprintf(fp,
        "(struct mbuf) { /* addr: 0x%0*" PRIxPTR " */\n"
        "%*snref = (int) %d,\n"
        "%*sflags = (unsigned int) 0x%04x,\n"
        "%*sMBUF_NOTOUCHBUF = (bit 0) %d,\n"
        "%*sMBUF_NOFREEBUF = (bit 1) %d,\n"
        "%*sMBUF_INLINEBUF = (bit 2) %d,\n"
        "%*scap = (size_t) %zu,\n"
        "%*slimit_min = (size_t) %zu,\n"
        "%*slimit_max = (size_t) %zu,\n"
        "%*slen = (size_t) %zu,\n"
        "%*s%s = (uint8_t *) 0x%0*" PRIxPTR ",\n"
        "%*s}"
        , (int)(2 * sizeof(void *)), (uintptr_t)mb
        , (lvl+1) * DUMP_LVL_SHIFT, "", mb->nref
        , (lvl+1) * DUMP_LVL_SHIFT, "", mb->flags
        , (lvl+2) * DUMP_LVL_SHIFT, "", !!(mb->flags & MBUF_NOTOUCHBUF)
        , (lvl+2) * DUMP_LVL_SHIFT, "", !!(mb->flags & MBUF_NOFREEBUF)
        , (lvl+2) * DUMP_LVL_SHIFT, "", !!(mb->flags & MBUF_INLINEBUF)
        , (lvl+1) * DUMP_LVL_SHIFT, "", mb->cap
        , (lvl+1) * DUMP_LVL_SHIFT, "", mb->limit_min
        , (lvl+1) * DUMP_LVL_SHIFT, "", mb->limit_max
        , (lvl+1) * DUMP_LVL_SHIFT, "", mb->len
        , (lvl+1) * DUMP_LVL_SHIFT, "", 
            (mb->flags & MBUF_INLINEBUF) ? "inline_buf" : "buf",
            (int)(2 * sizeof(void *)), (uintptr_t)MBUF_cdata(mb)
        , lvl * DUMP_LVL_SHIFT, ""
    );

}
