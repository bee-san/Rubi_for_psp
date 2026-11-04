#include "../include/rubi_discid.h"

static int upper(char c) { return c >= 'A' && c <= 'Z'; }
static int digit(char c) { return c >= '0' && c <= '9'; }

int rubi_discid_valid(const char *id)
{
    int i;
    if (!id)
        return 0;
    for (i = 0; i < 4; i++)
        if (!upper(id[i]))
            return 0;
    for (i = 4; i < 9; i++)
        if (!digit(id[i]))
            return 0;
    return id[9] == 0;
}

static int set(char out[RUBI_DISCID_SIZE], const char *letters, const char *digits)
{
    int i;
    for (i = 0; i < 4; i++)
        out[i] = letters[i];
    for (i = 0; i < 5; i++)
        out[4 + i] = digits[i];
    out[9] = 0;
    if (rubi_discid_valid(out))
        return 1;
    out[0] = 0;
    return 0;
}

int rubi_discid_from_umd_data(const char *buf, int len, char out[RUBI_DISCID_SIZE])
{
    out[0] = 0;
    if (!buf || len < 10 || buf[4] != '-')
        return 0;
    return set(out, buf, buf + 5);
}

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

int rubi_discid_from_sfo(const uint8_t *sfo, int len, char out[RUBI_DISCID_SIZE])
{
    uint32_t keys, values, count, i;
    out[0] = 0;
    if (!sfo || len < 20 || sfo[0] != 0 || sfo[1] != 'P' || sfo[2] != 'S' || sfo[3] != 'F')
        return 0;
    keys = le32(sfo + 8);
    values = le32(sfo + 12);
    count = le32(sfo + 16);
    if (keys > (uint32_t)len || values > (uint32_t)len || count > 256 || 20u + count * 16u > (uint32_t)len)
        return 0;
    for (i = 0; i < count; i++) {
        const uint8_t *e = sfo + 20 + i * 16;
        uint32_t koff = keys + le16(e), vlen = le32(e + 4), voff = values + le32(e + 12);
        const char *k = (const char *)sfo + koff;
        if (koff + 8 > (uint32_t)len)
            continue;
        if (k[0] == 'D' && k[1] == 'I' && k[2] == 'S' && k[3] == 'C' && k[4] == '_' && k[5] == 'I' && k[6] == 'D' &&
            k[7] == 0) {
            if (vlen < 9 || voff > (uint32_t)len || voff + 9 > (uint32_t)len)
                return 0;
            return set(out, (const char *)sfo + voff, (const char *)sfo + voff + 4);
        }
    }
    return 0;
}
