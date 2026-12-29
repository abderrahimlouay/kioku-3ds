// Plays the sounds of a card: MP3, Ogg Vorbis, Opus and WAV, decoded on the way by a second thread.
#include <opusfile.h>
#include <stdlib.h>
#include <string.h>
#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"
#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include "dr_wav.h"
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#undef C
#undef L
#undef R
#include "ui.h"

#define FRAMES 4096
#define BUFFERS 4
#define SOUNDS 8
typedef struct { uint8_t *data; size_t size; } Sound;
static Sound list[SOUNDS];
static int waiting;
static LightLock lock;
static LightEvent wake;
static Thread thread;
static volatile bool quit, stop;
static bool ready;
static int16_t *pcm;
static ndspWaveBuf waves[BUFFERS];

typedef struct { int kind, channels, rate; drmp3 mp3; drwav wav; stb_vorbis *vorbis; OggOpusFile *opus; } Decoder;
enum { NONE, MP3, WAV, VORBIS, OPUS };

static bool decoder_open(Decoder *d, const Sound *s)
{
    memset(d, 0, sizeof *d);
    if (s->size > 4 && !memcmp(s->data, "OggS", 4)) {
        int error;
        if ((d->vorbis = stb_vorbis_open_memory(s->data, s->size, &error, NULL))) {
            stb_vorbis_info i = stb_vorbis_get_info(d->vorbis);
            d->kind = VORBIS; d->rate = i.sample_rate; d->channels = i.channels > 1 ? 2 : 1;
        } else if ((d->opus = op_open_memory(s->data, s->size, &error))) { d->kind = OPUS; d->rate = 48000; d->channels = 2; }
    } else if (s->size > 4 && !memcmp(s->data, "RIFF", 4)) {
        if (drwav_init_memory(&d->wav, s->data, s->size, NULL)) { d->kind = WAV; d->rate = d->wav.sampleRate; d->channels = d->wav.channels; }
    } else if (drmp3_init_memory(&d->mp3, s->data, s->size, NULL)) { d->kind = MP3; d->rate = d->mp3.sampleRate; d->channels = d->mp3.channels; }
    return d->kind && d->channels >= 1 && d->channels <= 2 && d->rate > 0;
}
static int decoder_read(Decoder *d, int16_t *out)
{
    int done = 0;
    while (done < FRAMES) {
        int16_t *to = out + done * d->channels;
        int left = FRAMES - done, n = 0;
        if (d->kind == MP3) n = (int)drmp3_read_pcm_frames_s16(&d->mp3, left, to);
        else if (d->kind == WAV) n = (int)drwav_read_pcm_frames_s16(&d->wav, left, to);
        else if (d->kind == VORBIS) n = stb_vorbis_get_samples_short_interleaved(d->vorbis, d->channels, to, left * d->channels);
        else n = op_read_stereo(d->opus, to, left * 2);
        if (n <= 0) break;
        done += n;
    }
    return done;
}
static void decoder_close(Decoder *d)
{
    if (d->kind == MP3) drmp3_uninit(&d->mp3);
    if (d->kind == WAV) drwav_uninit(&d->wav);
    if (d->vorbis) stb_vorbis_close(d->vorbis);
    if (d->opus) op_free(d->opus);
}

static bool busy(void)
{
    for (int i = 0; i < BUFFERS; i++) if (waves[i].status == NDSP_WBUF_QUEUED || waves[i].status == NDSP_WBUF_PLAYING) return true;
    return false;
}
static void play(const Sound *s)
{
    static Decoder d;
    if (decoder_open(&d, s)) {
        ndspChnReset(0);
        ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
        ndspChnSetRate(0, d.rate);
        ndspChnSetFormat(0, d.channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
        memset(waves, 0, sizeof waves);
        for (int i = 0; !stop; i = (i + 1) % BUFFERS) {
            while (!stop && (waves[i].status == NDSP_WBUF_QUEUED || waves[i].status == NDSP_WBUF_PLAYING)) svcSleepThread(5000000);
            if (stop) break;
            int16_t *to = pcm + i * FRAMES * 2;
            int n = decoder_read(&d, to);
            if (!n) break;
            DSP_FlushDataCache(to, n * d.channels * 2);
            waves[i] = (ndspWaveBuf){.data_vaddr = to, .nsamples = n};
            ndspChnWaveBufAdd(0, &waves[i]);
        }
        while (!stop && busy()) svcSleepThread(5000000);
        if (stop) ndspChnWaveBufClear(0);
    }
    decoder_close(&d);
}
static void work(void *unused)
{
    (void)unused;
    while (!quit) {
        LightEvent_Wait(&wake);
        for (;;) {
            LightLock_Lock(&lock);
            Sound s = waiting ? list[0] : (Sound){0};
            if (waiting) memmove(list, list + 1, --waiting * sizeof *list);
            if (s.data) stop = false;
            LightLock_Unlock(&lock);
            if (!s.data) break;
            if (!quit) play(&s);
            free(s.data);
        }
    }
}

void audio_start(void)
{
    LightLock_Init(&lock);
    LightEvent_Init(&wake, RESET_ONESHOT);
    if (R_FAILED(ndspInit())) return; // the console's sound firmware was never dumped
    pcm = linearAlloc(FRAMES * 2 * 2 * BUFFERS);
    if (!pcm) { ndspExit(); return; }
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    thread = threadCreate(work, NULL, 64 * 1024, 0x2F, -2, false);
    ready = thread != NULL;
}
void audio_silence(void)
{
    if (!ready) return;
    LightLock_Lock(&lock);
    for (int i = 0; i < waiting; i++) free(list[i].data);
    waiting = 0;
    stop = true;
    LightLock_Unlock(&lock);
}
void audio_play(char **names, int count)
{
    if (!ready || !count) return;
    audio_silence();
    for (int i = 0; i < count && i < SOUNDS; i++) {
        Sound s;
        s.data = media_read(names[i], &s.size);
        if (!s.data) continue;
        LightLock_Lock(&lock);
        list[waiting++] = s;
        LightLock_Unlock(&lock);
    }
    LightEvent_Signal(&wake);
}
bool audio_ready(void) { return ready; }
void audio_stop(void)
{
    if (!ready) return;
    audio_silence();
    quit = true;
    LightEvent_Signal(&wake);
    threadJoin(thread, U64_MAX);
    threadFree(thread);
    linearFree(pcm);
    ndspExit();
}
