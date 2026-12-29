#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include <zstd.h>
#include "core.h"

#define CHUNK 0x8000
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }

bool zip_open(Zip *zip, const char *path)
{
    memset(zip, 0, sizeof *zip);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long length = ftell(f), tail = length < 66000 ? length : 66000;
    uint8_t *b = malloc(tail + 1), *dir = NULL;
    if (!b || fseek(f, length - tail, SEEK_SET) || fread(b, 1, tail, f) != (size_t)tail) goto fail;
    long e = tail - 22;
    while (e >= 0 && le32(b + e) != 0x06054B50) e--;
    if (e < 0) goto fail;
    uint32_t count = le16(b + e + 10), size = le32(b + e + 12), at = le32(b + e + 16);
    if (at == 0xFFFFFFFF || (count == 0xFFFF && e >= 20 && le32(b + e - 20) == 0x07064B50)) {
        // More than 65535 files: the real numbers are in the zip64 record.
        uint8_t r[56];
        if (e < 20 || le32(b + e - 20 + 12) || fseek(f, le32(b + e - 20 + 8), SEEK_SET) || fread(r, 1, 56, f) != 56
            || le32(r) != 0x06064B50 || le32(r + 52)) goto fail;
        count = le32(r + 32); size = le32(r + 40); at = le32(r + 48);
    }
    if (at > (uint32_t)length || size > (uint32_t)length - at || count > size / 46) goto fail;
    dir = malloc(size + 1);
    zip->entries = calloc(count + 1, sizeof *zip->entries);
    if (!dir || !zip->entries || fseek(f, at, SEEK_SET) || fread(dir, 1, size, f) != size) goto fail;
    for (uint32_t i = 0, p = 0; i < count; i++) {
        if (p + 46 > size || le32(dir + p) != 0x02014B50) goto fail;
        const uint8_t *h = dir + p;
        uint32_t name = le16(h + 28);
        if (p + 46 + name > size) goto fail;
        ZipEntry *z = &zip->entries[zip->count++];
        z->method = le16(h + 10); z->packed = le32(h + 20); z->size = le32(h + 24); z->at = le32(h + 42);
        snprintf(z->name, sizeof z->name, "%.*s", (int)name, (const char *)h + 46);
        z->number = z->name[0] >= '0' && z->name[0] <= '9' ? atoi(z->name) : -1;
        p += 46 + name + le16(h + 30) + le16(h + 32);
    }
    free(b); free(dir);
    zip->file = f;
    return true;
fail:
    free(b); free(dir); free(zip->entries); fclose(f);
    memset(zip, 0, sizeof *zip);
    return false;
}

void zip_close(Zip *zip)
{
    if (zip->file) fclose(zip->file);
    free(zip->entries);
    memset(zip, 0, sizeof *zip);
}

ZipEntry *zip_find(Zip *zip, const char *name)
{
    for (int i = 0; i < zip->count; i++) if (!strcmp(zip->entries[i].name, name)) return &zip->entries[i];
    return NULL;
}

typedef struct { Str *out; FILE *file; ZSTD_DStream *zstd; char *buffer; bool started, use_zstd, ok; } Sink;

static void sink_put(Sink *s, const void *data, size_t n)
{
    if (s->file) { if (fwrite(data, 1, n, s->file) != n) s->ok = false; return; }
    size_t before = s->out->n;
    str_add(s->out, data, n);
    if (s->out->n != before + n) s->ok = false;
}

static void sink(Sink *s, const uint8_t *data, size_t n)
{
    if (!n || !s->ok) return;
    if (!s->started) {
        s->started = true;
        if (s->use_zstd && n >= 4 && le32(data) == 0xFD2FB528) {
            s->zstd = ZSTD_createDStream();
            s->buffer = malloc(CHUNK);
            if (!s->zstd || !s->buffer) { s->ok = false; return; }
            ZSTD_initDStream(s->zstd);
            ZSTD_DCtx_setParameter(s->zstd, ZSTD_d_windowLogMax, 27);
        }
    }
    if (!s->zstd) { sink_put(s, data, n); return; }
    ZSTD_inBuffer in = {data, n, 0};
    ZSTD_outBuffer out;
    do {
        out = (ZSTD_outBuffer){s->buffer, CHUNK, 0};
        size_t r = ZSTD_decompressStream(s->zstd, &out, &in);
        if (ZSTD_isError(r)) { s->ok = false; return; }
        sink_put(s, s->buffer, out.pos);
    } while (s->ok && (in.pos < in.size || out.pos == out.size));
}

bool zip_unpack(void *file, const ZipEntry *z, bool zstd, Str *out, const char *path, Progress progress)
{
    uint8_t h[30], *in = malloc(CHUNK), *plain = malloc(CHUNK);
    Sink s = {out, NULL, NULL, NULL, false, zstd, in && plain};
    z_stream d = {0};
    bool deflated = z->method == 8, open = false;
    if (z->method != 0 && z->method != 8) s.ok = false;
    if (s.ok && (fseek(file, z->at, SEEK_SET) || fread(h, 1, 30, file) != 30 || le32(h) != 0x04034B50
        || fseek(file, le16(h + 26) + le16(h + 28), SEEK_CUR))) s.ok = false;
    if (s.ok && path && !(s.file = fopen(path, "wb"))) s.ok = false;
    if (s.ok && deflated && !(open = inflateInit2(&d, -15) == Z_OK)) s.ok = false;
    for (uint32_t left = z->packed; s.ok && left; ) {
        size_t n = left < CHUNK ? left : CHUNK;
        if (fread(in, 1, n, file) != n) { s.ok = false; break; }
        left -= n;
        if (progress) progress("Unpacking", z->packed - left, z->packed);
        if (!deflated) { sink(&s, in, n); continue; }
        d.next_in = in; d.avail_in = n;
        do {
            d.next_out = plain; d.avail_out = CHUNK;
            int r = inflate(&d, Z_NO_FLUSH);
            if (r != Z_OK && r != Z_STREAM_END && r != Z_BUF_ERROR) { s.ok = false; break; }
            sink(&s, plain, CHUNK - d.avail_out);
            if (r == Z_STREAM_END) { left = 0; break; }
        } while (d.avail_out == 0 && s.ok);
    }
    if (open) inflateEnd(&d);
    if (s.zstd) ZSTD_freeDStream(s.zstd);
    if (s.file && fclose(s.file)) s.ok = false;
    free(s.buffer); free(in); free(plain);
    return s.ok;
}
