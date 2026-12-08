/* Trimmed configuration for miniaudio.
 *
 * Only MA_NO_* switches belong here - NEVER MINIAUDIO_IMPLEMENTATION:
 * that macro belongs to the single translation unit miniaudio.c, and once it
 * leaks into another TU you end up with two copies of the implementation
 * (link-time "multiple definition of `ma_version`").
 *
 * Everywhere miniaudio.h is included, this file must be included first, so that
 * the declarations and the implementation agree on the same set of macros;
 * otherwise the struct layout / enum values diverge, which is undefined
 * behaviour.
 *
 * The player only needs "device output + format conversion + pcm ring buffer";
 * decoding / encoding / waveform generation / resource manager / engine / node
 * graph are all unused.
 * Measured: Release(-O2) 16.1s -> 6.9s, object file 720KB -> 316KB. */
#ifndef MA_CONFIG_H
#define MA_CONFIG_H

#define MA_NO_DECODING              /* ma_decoder: decoding is left to FFmpeg */
#define MA_NO_ENCODING              /* ma_encoder */
#define MA_NO_GENERATION            /* ma_waveform / ma_noise / ma_delay */
#define MA_NO_RESOURCE_MANAGER      /* async resource loading */
#define MA_NO_NODE_GRAPH            /* node graph */
#define MA_NO_ENGINE                /* high-level engine (depends on node graph) */
#define MA_NO_NULL                  /* null backend, a placeholder device; unused */

#endif /* MA_CONFIG_H */
