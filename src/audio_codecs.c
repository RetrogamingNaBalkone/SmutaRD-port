#include "audio_codecs.h"
#include <stdlib.h>

// Decode only. SDL owns the audio device and mixing.
#define MA_NO_DEVICE_IO
#define MA_NO_ENGINE
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#define MA_NO_MP3
#define MA_NO_WAV
#define STB_VORBIS_HEADER_ONLY
#include "../third_party/audio/stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#include "../third_party/audio/miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "../third_party/audio/stb_vorbis.c"

struct TrackDecoder {
    ma_decoder decoder;
};

TrackDecoder *track_open(const void *data, size_t size) {
    TrackDecoder *t = malloc(sizeof(*t));
    if (!t)
        return NULL;
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_s16, 2, 44100);
    if (ma_decoder_init_memory(data, size, &cfg, &t->decoder) != MA_SUCCESS) {
        free(t);
        return NULL;
    }
    return t;
}

size_t track_read(TrackDecoder *t, int16_t *output, size_t frames) {
    ma_uint64 n = 0;
    ma_decoder_read_pcm_frames(&t->decoder, output, frames, &n);
    return (size_t)n;
}
int track_rewind(TrackDecoder *t) { return ma_decoder_seek_to_pcm_frame(&t->decoder, 0) == MA_SUCCESS; }
void track_close(TrackDecoder *t) {
    if (t) {
        ma_decoder_uninit(&t->decoder);
        free(t);
    }
}
