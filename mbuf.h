// vi: ts=4:sts=4:sw=4:et:noai:nosi:nu:syn=off

#ifndef __MBUF_H__
#define __MBUF_H__

#include <stdlib.h>
#include <stdint.h>

typedef struct mbuf {
    int nref;
    unsigned int flags;

/* MBUF_NOTOUCHBUF
 *     Нельзя изменять блок памяти, т.е. нельзя выполнять realloc().
 * MBUF_NOFREEBUF
 *     Нельзя удалять блок памяти, т.е. выполнять free().
 * MBUF_INLINEBUF
 *     Данные находятся непосредственно в структуре, в массиве inline_buf, а
 *     не в отдельном блоке, на который указывает buf. Обязательно вместе с
 *     этим битом выставлять MBUF_NOTOUCHBUF и MBUF_NOFREEBUF.
 */
#define MBUF_NOTOUCHBUF 1
#define MBUF_NOFREEBUF  2
#define MBUF_INLINEBUF  4

    size_t cap;
    size_t limit_min;
    size_t limit_max;
    size_t len;
    union {
        uint8_t *buf;
        uint8_t inline_buf[];
    };
} MBUF;

#define MBUF_INITIALIZER(mb) \
    { \
        .nref = 1, \
        .flags = 0, \
        .cap = 0, \
        .limit_min = 128, \
        .limit_max = 0, \
        .len = 0, \
        .buf = NULL \
    }

#define MBUF_INITIALIZER2(mb, _flags, _cap, _limit_min, _limit_max, _buf) \
    { \
        .nref = 1, \
        .flags = _flags, \
        .cap = _cap, \
        .limit_min = _limit_min, \
        .limit_max = _limit_max, \
        .len = 0, \
        .buf = _buf \
    }

#define MBUF_INITIALIZER_STATIC(mb, static_buf, static_cap) \
    { \
        .nref = 1, \
        .flags = MBUF_NOTOUCHBUF|MBUF_NOFREEBUF, \
        .cap = static_cap, \
        .limit_min = static_cap, \
        .limit_max = static_cap, \
        .len = 0, \
        .buf = static_buf \
    }

#define MBUF_INITIALIZER_INLINE(mb, inline_cap) \
    { \
        .nref = 1, \
        .flags = MBUF_NOTOUCHBUF|MBUF_NOFREEBUF|MBUF_INLINEBUF, \
        .cap = inline_cap, \
        .limit_min = inline_cap, \
        .limit_max = inline_cap, \
        .len = 0 \
    }

static inline uint8_t *MBUF_data(MBUF *mb) {
    return (mb->flags & MBUF_INLINEBUF) ? mb->inline_buf : mb->buf;
}
static inline uint8_t const *MBUF_cdata(MBUF const *mb) {
    return (mb->flags & MBUF_INLINEBUF) ? mb->inline_buf : mb->buf;
}

inline void MBUF_init2(MBUF *mb, unsigned int flags, size_t cap,
        size_t limit_min, size_t limit_max, size_t len, void *buf)
{
    mb->nref = 1;
    mb->flags = flags;
    mb->cap = cap;
    mb->limit_min = limit_min;
    mb->limit_max = limit_max;
    mb->len = len;
    mb->buf = buf;
}
inline void MBUF_init(MBUF *mb) {
    MBUF_init2(mb, 0, 0, 128, 0, 0, NULL);
}
inline void MBUF_init_static(MBUF *mb, void *static_buf, size_t static_cap) {
    MBUF_init2(mb, MBUF_NOTOUCHBUF|MBUF_NOFREEBUF, static_cap,
        static_cap, static_cap, 0, static_buf);
}
inline void MBUF_init_inline(MBUF *mb, size_t inline_cap) {
    MBUF_init2(mb, MBUF_NOTOUCHBUF|MBUF_NOFREEBUF|MBUF_INLINEBUF, inline_cap,
        inline_cap, inline_cap, 0, NULL);
}

inline void MBUF_fini(MBUF *mb) {
    if (mb->nref != 1)
        panic("Количество ссылок на объект должно быть равно 1 "
            "(имеем %d).", mb->nref);
    if (!(mb->flags & MBUF_NOFREEBUF))
        if (mb->buf)
            free(mb->buf);
}

inline MBUF *MBUF_attach(MBUF *mb) {
    assert(mb->nref > 0);
    mb->nref++;
    return mb;
}

inline void MBUF_detach(MBUF *mb) {
    assert(mb->nref > 0);
    if (mb->nref == 1) {
        MBUF_fini(mb);
        free(mb);
    } else
        mb->nref--;
}

MBUF *MBUF_create(size_t size);
MBUF *MBUF_create2(size_t size, size_t limit_min, size_t limit_max);
MBUF *MBUF_create_static(void *static_buf, size_t static_cap);
MBUF *MBUF_create_inline(size_t inline_cap);

int MBUF_resize(MBUF *mb, size_t size);

inline int MBUF_reserve(MBUF *mb, size_t size) {
    return size > mb->cap ? MBUF_resize(mb, size) : 0;
}

inline size_t   MBUF_len(MBUF const *mb) { return mb->len; }
inline void     MBUF_reset(MBUF *mb) { mb->len = 0; }

int             MBUF_addc(MBUF *mb, int c);
int             MBUF_add(MBUF *mb, void const *buf, size_t n);

void            MBUF_dump(MBUF const *mb, FILE *fp, int lvl);

#endif
