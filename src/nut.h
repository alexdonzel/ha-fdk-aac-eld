/* SPDX-License-Identifier: Apache-2.0
 * Single-stream NUT v3 for live AAC-ELD. No seeking or index.
 * All timestamps are in samples. A syncpoint per audio packet keeps
 * recovery independent of previous packets and bounds the distance.
 */
struct nut_buf {
    uint8_t data[512];
    size_t n;
};

static void nut_v(struct nut_buf *b, uint64_t v)
{
    if (v >= 128)
        nut_v(b, v >> 7);
    b->data[b->n++] = v & 127;
    /* Mark all earlier groups of this integer as continuing. */
    if (v >= 128)
        b->data[b->n - 2] |= 128;
}

static void nut_crc(struct nut_buf *b)
{
    uint32_t crc = 0;
    for (size_t i = 0; i < b->n; i++) {
        crc ^= (uint32_t)b->data[i] << 24;
        for (int j = 0; j < 8; j++)
            crc = (crc << 1) ^ ((crc >> 31) ? 0x04c11db7u : 0);
    }
    for (int shift = 24; shift >= 0; shift -= 8)
        b->data[b->n++] = (uint8_t)(crc >> shift);
}

static int nut_packet(uint64_t code, struct nut_buf *body)
{
    struct nut_buf prefix = {0};
    for (int shift = 56; shift >= 0; shift -= 8)
        prefix.data[prefix.n++] = (uint8_t)(code >> shift);
    nut_crc(body);
    nut_v(&prefix, body->n);
    return fwrite(prefix.data, 1, prefix.n, stdout) == prefix.n &&
           fwrite(body->data, 1, body->n, stdout) == body->n ? 0 : -1;
}

static int nut_start(const uint8_t *asc, size_t size)
{
    static const char id[] = "nut/multimedia container";
    if (!size || size > 256 || fwrite(id, 1, sizeof id, stdout) != sizeof id)
        return -1;
    /* One 1/16000 clock. Code 1 carries a keyframe, explicit PTS,
     * length and checksum. Reserve 'N' and invalidate all other codes. */
    const unsigned main_fields[] = {
        3, 1, 32767, 1, 1, 16000, 8192, 0, 1|8|32|64, 0,
        8192, 6, 0, 1, 0, 0, 0, 253, 0
    };
    struct nut_buf b = {0};
    for (size_t i = 0; i < sizeof main_fields / sizeof *main_fields; i++)
        nut_v(&b, main_fields[i]);
    if (nut_packet(UINT64_C(0x4e4d7a561f5f04ad), &b))
        return -1;
    /* Stream 0, audio, WAVE_FORMAT_AAC, 14-bit PTS, FDK's actual ASC. */
    b = (struct nut_buf){{0, 1, 2, 0xff, 0, 0, 14}, 7};
    nut_v(&b, 16000);
    nut_v(&b, 0);
    nut_v(&b, 0);
    nut_v(&b, size);
    memcpy(b.data + b.n, asc, size);
    b.n += size;
    nut_v(&b, 16000);
    nut_v(&b, 1);
    nut_v(&b, 1);
    return nut_packet(UINT64_C(0x4e5311405bf2f9db), &b) || fflush(stdout) ? -1 : 0;
}

static int nut_frame(uint64_t pts, const uint8_t *au, size_t size)
{
    struct nut_buf b = {0};
    nut_v(&b, pts);
    nut_v(&b, 0);
    if (nut_packet(UINT64_C(0x4e4be4adeeca4569), &b))
        return -1;
    b = (struct nut_buf){{1}, 1};
    nut_v(&b, pts + (1u << 14));
    nut_v(&b, size);
    nut_crc(&b);
    if (fwrite(b.data, 1, b.n, stdout) != b.n ||
        fwrite(au, 1, size, stdout) != size)
        return -1;
    return fflush(stdout);
}
