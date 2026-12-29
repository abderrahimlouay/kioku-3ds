#include <stdlib.h>
#include <string.h>
#include <turbojpeg.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_THREAD_LOCALS
#include "stb_image.h"
#include "ui.h"

static uint8_t *decode_jpeg(const uint8_t *data, size_t size, int max_width, int max_height, int *w, int *h)
{
    tjhandle t = tjInitDecompress();
    int sub, space, count;
    uint8_t *out = NULL;
    if (t && !tjDecompressHeader3(t, data, size, w, h, &sub, &space)) {
        tjscalingfactor *f = tjGetScalingFactors(&count), best = {1, 1};
        // The smallest version that still covers the place it goes to.
        for (int i = 0; i < count; i++) {
            int a = TJSCALED(*w, f[i]), b = TJSCALED(*h, f[i]);
            if (f[i].num <= f[i].denom && (a >= max_width || b >= max_height) && f[i].num * best.denom < best.num * f[i].denom) best = f[i];
        }
        int a = TJSCALED(*w, best), b = TJSCALED(*h, best);
        if ((int64_t)a * b < 4000000 && (out = malloc(a * b * 4)) && tjDecompress2(t, data, size, out, a, 0, b, TJPF_RGBA, TJFLAG_FASTDCT) && tjGetErrorCode(t) == TJERR_FATAL) { free(out); out = NULL; }
        *w = a; *h = b;
    }
    if (t) tjDestroy(t);
    return out;
}

Picture *picture_load(const char *name, int max_width, int max_height)
{
    size_t size;
    uint8_t *file = media_read(name, &size), *rgba = NULL;
    int w = 0, h = 0, n;
    if (!file) return NULL;
    if (size > 4 && file[0] == 0xFF && file[1] == 0xD8) rgba = decode_jpeg(file, size, max_width, max_height, &w, &h);
    else if (stbi_info_from_memory(file, size, &w, &h, &n) && (int64_t)w * h < 4000000) rgba = stbi_load_from_memory(file, size, &w, &h, &n, 4);
    free(file);
    if (!rgba || w < 1 || h < 1) { free(rgba); return NULL; }
    float scale = 1;
    if (w * scale > max_width) scale = (float)max_width / w;
    if (h * scale > max_height) scale = (float)max_height / h;
    int tw = (int)(w * scale + .5f), th = (int)(h * scale + .5f), pw = 8, ph = 8;
    if (tw < 1) tw = 1;
    if (th < 1) th = 1;
    while (pw < tw) pw *= 2;
    while (ph < th) ph *= 2;
    Picture *p = calloc(1, sizeof *p);
    if (!p || !C3D_TexInit(&p->tex, pw, ph, GPU_RGBA8)) { free(p); free(rgba); return NULL; }
    memset(p->tex.data, 0, p->tex.size);
    uint8_t *out = p->tex.data;
    for (int y = 0; y < th; y++) {
        int y0 = (int)((int64_t)y * h / th), y1 = (int)((int64_t)(y + 1) * h / th);
        if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < tw; x++) {
            int x0 = (int)((int64_t)x * w / tw), x1 = (int)((int64_t)(x + 1) * w / tw);
            if (x1 <= x0) x1 = x0 + 1;
            uint32_t r = 0, g = 0, b = 0, a = 0, count = (x1 - x0) * (y1 - y0);
            for (int v = y0; v < y1; v++) for (const uint8_t *q = rgba + (v * w + x0) * 4, *e = q + (x1 - x0) * 4; q < e; q += 4) { r += q[0] * q[3]; g += q[1] * q[3]; b += q[2] * q[3]; a += q[3]; }
            int in = (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3;
            uint8_t *o = out + ((y / 8 * (pw / 8) + x / 8) * 64 + in) * 4;
            o[0] = a / count;
            if (a) { o[1] = b / a; o[2] = g / a; o[3] = r / a; }
        }
    }
    free(rgba);
    C3D_TexFlush(&p->tex);
    C3D_TexSetFilter(&p->tex, GPU_NEAREST, GPU_NEAREST);
    p->width = tw; p->height = th;
    p->sub = (Tex3DS_SubTexture){tw, th, 0, 1, (float)tw / pw, 1 - (float)th / ph};
    return p;
}
void picture_free(Picture *p)
{
    if (!p) return;
    C3D_TexDelete(&p->tex);
    free(p);
}
