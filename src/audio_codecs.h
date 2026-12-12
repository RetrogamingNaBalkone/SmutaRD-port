#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct TrackDecoder TrackDecoder;
// Compressed bytes must outlive the decoder.
TrackDecoder *track_open(const void *data, size_t size);
size_t track_read(TrackDecoder *track, int16_t *stereo, size_t frames);
int track_rewind(TrackDecoder *track);
void track_close(TrackDecoder *track);
#ifdef __cplusplus
}
#endif
