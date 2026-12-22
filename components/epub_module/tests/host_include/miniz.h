#include <assert.h>
#include <zlib.h>

typedef z_stream tinfl_decompressor;
typedef enum {
    TINFL_STATUS_FAILED = -1,
    TINFL_STATUS_DONE,
    TINFL_STATUS_NEEDS_MORE_INPUT,
    TINFL_STATUS_HAS_MORE_OUTPUT,
} tinfl_status;

#define TINFL_FLAG_PARSE_ZLIB_HEADER 1
#define TINFL_FLAG_HAS_MORE_INPUT 2
#define TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF 4
#define tinfl_init(d) do { *(d) = (z_stream){0}; assert(inflateInit2((d), -15) == Z_OK); } while (0)
#define mz_crc32 crc32_z

static inline tinfl_status tinfl_decompress(tinfl_decompressor *state,
                                            const unsigned char *in, size_t *in_size,
                                            unsigned char *start, unsigned char *out,
                                            size_t *out_size, unsigned flags)
{
    (void)start;
    if ((flags & TINFL_FLAG_PARSE_ZLIB_HEADER) && !state->total_in)
        assert(inflateReset2(state, 15) == Z_OK);
    state->next_in = (Bytef *)in;
    state->avail_in = (uInt)*in_size;
    state->next_out = out;
    state->avail_out = (uInt)*out_size;
    int result = inflate(state, Z_NO_FLUSH);
    *in_size -= state->avail_in;
    *out_size -= state->avail_out;
    if (flags & TINFL_FLAG_PARSE_ZLIB_HEADER) {
        if (result == Z_STREAM_END) return TINFL_STATUS_DONE;
        return result == Z_OK && !state->avail_out ? TINFL_STATUS_HAS_MORE_OUTPUT : TINFL_STATUS_FAILED;
    }
    if (result == Z_STREAM_END) {
        inflateEnd(state);
        return TINFL_STATUS_DONE;
    }
    if (result == Z_OK && !state->avail_in && state->avail_out &&
        (flags & TINFL_FLAG_HAS_MORE_INPUT)) {
        return TINFL_STATUS_NEEDS_MORE_INPUT;
    }
    inflateEnd(state);
    return TINFL_STATUS_FAILED;
}
