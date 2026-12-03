// vi: ts=4:sts=4:sw=4:et:noai:nosi:nu:syn=off

#include <stdlib.h>

#include "foo.h"

/* BER_get_tlv - извлекает очередной TLV-элемент (Tag-Length-Value)
 *               в кодировке ASN.1 BER из входного буфера.
 *
 * Параметры:
 *   tag     - выходной указатель для записи однобайтового тега (0x00..0xFF).
 *   len     - выходной указатель для записи длины поля значения (Value) в байтах.
 *   val     - выходной указатель; устанавливается на начало данных (Value)
 *             непосредственно внутри входного буфера buf (копирование не выполняется).
 *   buf     - входной буфер с данными в формате ASN.1 BER.
 *   buf_len - размер доступных данных в буфере buf (в байтах).
 *
 * Возвращаемое значение:
 *    1 - элемент успешно разобран, поля tag, len и val заполнены;
 *    0 - буфер пуст (buf_len == 0), нормальное завершение обхода;
 *   -1 - ошибка формата (неполный пакет, многобайтовый тег (tag & 0x1f) == 0x1f,
 *        некорректная длина поля длины); errno равно EBADMSG.
 *
 * Примечания:
 *   Поддерживаются только однобайтовые теги и определённая длина (короткая
 *   форма 0..127 и длинная форма 1..4 байта), что соответствует профилю ACSE
 *   стандартов DLMS / СПОДЭС.
 */
int BER_get_tlv(int *tag, size_t *len, uint8_t **val, uint8_t *buf, size_t buf_len) {
    int _tag;
    size_t _len, hdr_len;

    if (!buf_len)
        return 0;
    if (buf_len < 2)
        eret2_set(-1, EBADMSG, "Недостаточно данных для разбора.");
    _tag = buf[0];
    if ((_tag & 0x1f) == 0x1f)
        eret2_set(-1, EBADMSG, "Многобайтовые BER-теги не поддерживаются.");
    hdr_len = 2;
    _len = buf[1];
    if (_len & 0x80) {
        int nlen = _len & 0x7f;
        if (!nlen)
            eret2_set(-1, EBADMSG, "Длина поля длины не может быть 0.");
        if (nlen > 4)
            eret2_set(-1, EBADMSG, "Длина поля длины не может быть больше 4.");
        if (buf_len < 2 + nlen)
            eret2_set(-1, EBADMSG, "Недостаточно данных для разбора.");
        hdr_len += nlen;

        _len = 0;
        for (int i = 0; i < nlen; i++)
            _len = (_len << 8) | buf[2 + i];
    }
    if (buf_len < hdr_len + _len)
        eret2_set(-1, EBADMSG, "Недостаточно данных для разбора.");
    *tag = _tag;
    *len = _len;
    *val = buf + hdr_len;
    return 1;
}
