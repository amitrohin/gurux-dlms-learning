// vi: ts=4:sts=4:sw=4:et:noai:nosi:nu:syn=off

#ifndef __FOO_SPODES_BER_H__
#define __FOO_SPODES_BER_H__

#include <stdlib.h>

#include "foo.h"

int BER_get_tlv(int *tag, size_t *len, uint8_t **val, uint8_t *buf, size_t buf_len);

#endif
