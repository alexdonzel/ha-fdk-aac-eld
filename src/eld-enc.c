/*
 * eld-enc: encode 16-bit PCM to raw AAC-ELD frames with the Fraunhofer FDK AAC
 * library, for two-way audio with HomeKit cameras and video doorbells.
 *
 * Input:  interleaved signed 16-bit little-endian PCM on stdin.
 * Output: one record per encoded frame on stdout, a 2-byte big-endian length
 *         followed by the raw access unit (no ADTS or LATM framing).
 *
 * Options:
 *   -r RATE      sample rate in Hz (default 16000)
 *   -c CHANNELS  1 or 2 (default 1)
 *   -b BITRATE   bit rate in bit/s (default 24000)
 *   -f FRAME     samples per frame, 480 or 512 (default 480)
 *   --nut        NUT v3, 16 kHz mono, 480 samples per packet
 *   --loas       output self-framing LOAS
 *   --asc        print the AudioSpecificConfig as hex and exit
 *   --selftest   encode a test tone, decode it again and check the result
 *
 * Copyright 2026 Alexandre Donzel. Licensed under the Apache License 2.0.
 * The FDK AAC library it links to has its own licence: see NOTICE-FDK-AAC.
 */

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fdk-aac/aacdecoder_lib.h"
#include "fdk-aac/aacenc_lib.h"

#define AOT_ER_AAC_ELD_VALUE 39
#define MAX_CHANNELS 2
#define MAX_FRAME 512
#define MAX_AU 2048

struct options {
    int rate, channels, bitrate, frame;
    int asc, selftest, loas, nut;
};

static int open_encoder(HANDLE_AACENCODER *enc, const struct options *o)
{
    if (aacEncOpen(enc, 0, (UINT)o->channels) != AACENC_OK)
        return -1;
    const struct { AACENC_PARAM p; UINT v; } params[] = {
        { AACENC_AOT, AOT_ER_AAC_ELD_VALUE },
        { AACENC_SBR_MODE, 0 },  /* plain ELD, as HomeKit expects */
        { AACENC_GRANULE_LENGTH, (UINT)o->frame },
        { AACENC_SAMPLERATE, (UINT)o->rate },
        { AACENC_CHANNELMODE, o->channels == 2 ? MODE_2 : MODE_1 },
        { AACENC_BITRATEMODE, 0 },  /* constant bit rate */
        { AACENC_BITRATE, (UINT)o->bitrate },
        { AACENC_TRANSMUX, o->loas ? TT_MP4_LOAS : TT_MP4_RAW },
        /* LOAS: repeat the stream config in every frame, so a reader can
           start at any frame */
        { AACENC_HEADER_PERIOD, o->loas ? 1 : 0 },
        { AACENC_AFTERBURNER, 1 },
    };
    for (size_t i = 0; i < sizeof(params) / sizeof(params[0]); i++) {
        if (aacEncoder_SetParam(*enc, params[i].p, params[i].v) != AACENC_OK) {
            fprintf(stderr, "eld-enc: unsupported setting %d=%u\n",
                    (int)params[i].p, params[i].v);
            return -1;
        }
    }
    /* A call without buffers applies the settings */
    if (aacEncEncode(*enc, NULL, NULL, NULL, NULL) != AACENC_OK) {
        fprintf(stderr, "eld-enc: encoder rejected the settings\n");
        return -1;
    }
    return 0;
}

/* Encode one frame of PCM (or flush with pcm == NULL). Returns AU size. */
static int encode(HANDLE_AACENCODER enc, int16_t *pcm, int samples,
                  uint8_t *au, int au_max)
{
    void *in_ptr = pcm, *out_ptr = au;
    INT in_id = IN_AUDIO_DATA, out_id = OUT_BITSTREAM_DATA;
    INT in_size = samples * (INT)sizeof(int16_t), in_el = sizeof(int16_t);
    INT out_size = au_max, out_el = 1;
    AACENC_BufDesc in_buf = { 1, &in_ptr, &in_id, &in_size, &in_el };
    AACENC_BufDesc out_buf = { 1, &out_ptr, &out_id, &out_size, &out_el };
    AACENC_InArgs in_args = { pcm ? samples : -1, 0 };
    AACENC_OutArgs out_args = { 0 };

    AACENC_ERROR err = aacEncEncode(enc, pcm ? &in_buf : NULL, &out_buf,
                                    &in_args, &out_args);
    if (err == AACENC_ENCODE_EOF)
        return 0;
    if (err != AACENC_OK)
        return -1;
    return out_args.numOutBytes;
}

static int read_full(FILE *f, void *buf, size_t len)
{
    size_t got = fread(buf, 1, len, f);
    return got == len ? 0 : (got == 0 ? 1 : -1);
}

static int write_au(const uint8_t *au, int len, int loas)
{
    /* LOAS frames are self-delimiting; raw frames get a length prefix */
    uint8_t hdr[2] = { (uint8_t)(len >> 8), (uint8_t)len };
    if ((!loas && fwrite(hdr, 1, 2, stdout) != 2) ||
        fwrite(au, 1, (size_t)len, stdout) != (size_t)len)
        return -1;
    /* Talk-back is live audio, so hand each frame on immediately */
    return fflush(stdout);
}

#include "nut.h"

static int run(HANDLE_AACENCODER enc, const struct options *o)
{
    int16_t pcm[MAX_FRAME * MAX_CHANNELS];
    uint8_t au[MAX_AU];
    int samples = o->frame * o->channels;

    uint64_t pts = 0;
    for (;;) {
        int r = read_full(stdin, pcm, (size_t)samples * sizeof(int16_t));
        if (r < 0) {
            fprintf(stderr, "eld-enc: input ended mid-frame\n");
            return 1;
        }
        int n = encode(enc, r == 0 ? pcm : NULL, samples, au, sizeof(au));
        if (n < 0) {
            fprintf(stderr, "eld-enc: encoding failed\n");
            return 1;
        }
        if (n > 0) {
            int ret = o->nut ? nut_frame(pts, au, n) : write_au(au, n, o->loas);
            if (ret < 0)
                return errno == EPIPE ? 0 : 1;
            pts += o->frame;
        }
        if (r == 1 && n == 0)
            return 0;
    }
}

/* Encode a 1 kHz tone, decode it with the same library and check the SNR. */
static int selftest(HANDLE_AACENCODER enc, const AACENC_InfoStruct *info,
                    const struct options *o)
{
    HANDLE_AACDECODER dec = aacDecoder_Open(TT_MP4_RAW, 1);
    UCHAR *conf = (UCHAR *)info->confBuf;
    UINT conf_len = info->confSize;
    if (!dec || aacDecoder_ConfigRaw(dec, &conf, &conf_len) != AAC_DEC_OK) {
        fprintf(stderr, "selftest: decoder rejected the config\n");
        return 1;
    }

    const int frames = 200, n = o->frame * o->channels;
    int16_t pcm[MAX_FRAME * MAX_CHANNELS], out[MAX_FRAME * MAX_CHANNELS * 2];
    uint8_t au[MAX_AU];
    double *ref = calloc((size_t)frames * (size_t)n, sizeof(double));
    double *got = calloc((size_t)frames * (size_t)n, sizeof(double));
    int ref_len = 0, got_len = 0;
    if (!ref || !got)
        return 1;

    for (int f = 0; f <= frames + 8; f++) {
        int flush = f >= frames;
        for (int i = 0; i < n && !flush; i++) {
            int t = f * o->frame + i / o->channels;
            pcm[i] = (int16_t)(8000.0 * sin(2.0 * M_PI * 1000.0 * t / o->rate));
            ref[ref_len++] = pcm[i];
        }
        int len = encode(enc, flush ? NULL : pcm, n, au, sizeof(au));
        if (len < 0)
            return 1;
        if (len == 0)
            continue;
        UCHAR *p = au;
        UINT size = (UINT)len, valid = (UINT)len;
        if (aacDecoder_Fill(dec, &p, &size, &valid) != AAC_DEC_OK ||
            aacDecoder_DecodeFrame(dec, out, sizeof(out) / sizeof(out[0]), 0) != AAC_DEC_OK) {
            fprintf(stderr, "selftest: decoding failed\n");
            return 1;
        }
        for (int i = 0; i < n && got_len < frames * n; i++)
            got[got_len++] = out[i];
    }

    /* The codec delays the signal, so compare at the best alignment */
    double best = -1e9;
    for (int d = 0; d < 4 * n; d++) {
        double sig = 0, err = 0;
        for (int i = 20 * n; i + d < got_len && i < ref_len - 20 * n; i++) {
            sig += ref[i] * ref[i];
            err += (got[i + d] - ref[i]) * (got[i + d] - ref[i]);
        }
        double snr = 10.0 * log10(sig / (err + 1e-9));
        if (snr > best)
            best = snr;
    }
    aacDecoder_Close(dec);
    free(ref);
    free(got);
    printf("selftest: %d Hz, %d ch, %d samples/frame, %d bit/s: %.1f dB SNR\n",
           o->rate, o->channels, o->frame, o->bitrate, best);
    return best > 20.0 ? 0 : 1;
}

static int parse(int argc, char **argv, struct options *o)
{
    *o = (struct options){ 16000, 1, 24000, 480, 0, 0, 0, 0 };
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--asc"))
            o->asc = 1;
        else if (!strcmp(a, "--selftest"))
            o->selftest = 1;
        else if (!strcmp(a, "--nut"))
            o->nut = 1;
        else if (!strcmp(a, "--loas"))
            o->loas = 1;
        else if (i + 1 < argc && (!strcmp(a, "-r") || !strcmp(a, "-c") ||
                                  !strcmp(a, "-b") || !strcmp(a, "-f"))) {
            int v = atoi(argv[++i]);
            switch (a[1]) {
            case 'r': o->rate = v; break;
            case 'c': o->channels = v; break;
            case 'b': o->bitrate = v; break;
            case 'f': o->frame = v; break;
            }
        } else
            return -1;
    }
    if (o->nut && (o->loas || o->selftest || o->asc || o->channels != 1 ||
                   o->rate != 16000 || o->frame != 480))
        return -1;
    if (o->selftest)
        o->loas = 0; /* the selftest decodes raw frames */
    if (o->channels < 1 || o->channels > MAX_CHANNELS ||
        (o->frame != 480 && o->frame != 512) || o->rate <= 0 || o->bitrate <= 0)
        return -1;
    return 0;
}

int main(int argc, char **argv)
{
    struct options o;
    if (parse(argc, argv, &o) < 0) {
        fprintf(stderr, "usage: eld-enc [-r rate] [-c channels] [-b bitrate] "
                        "[-f 480|512] [--loas | --nut] [--asc | --selftest] < pcm > frames\n");
        return 2;
    }

    HANDLE_AACENCODER enc;
    if (open_encoder(&enc, &o) < 0)
        return 1;
    AACENC_InfoStruct info;
    if (aacEncInfo(enc, &info) != AACENC_OK)
        return 1;

    int ret;
    if (o.asc) {
        for (UINT i = 0; i < info.confSize; i++)
            printf("%02x", info.confBuf[i]);
        printf("\n");
        ret = 0;
    } else if (o.selftest) {
        ret = selftest(enc, &info, &o);
    } else {
        ret = o.nut && nut_start(info.confBuf, info.confSize) ? 1 : run(enc, &o);
    }
    aacEncClose(&enc);
    return ret;
}
