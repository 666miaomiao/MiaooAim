#include "image_png_decode.h"
#include "lodepng.h"
#include "sdkconfig.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(CONFIG_MIAOOAIM_PNG_OFFICIAL)
#include "png.h"
#endif

typedef struct {
    FILE *file;
    const uint8_t *bytes;
    size_t length, position;
    size_t live, peak;
    esp_err_t error;
    int64_t read_us;
    uint8_t *pixels, *row;
#if defined(CONFIG_MIAOOAIM_PNG_OFFICIAL)
    png_structp png;
    png_infop info;
#endif
} png_session_t;

static void *png_buffer(size_t bytes)
{
    void *p = NULL;
#ifdef CONFIG_SPIRAM
    if (bytes >= 4096) p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
    return p ? p : heap_caps_malloc(bytes, MALLOC_CAP_8BIT);
}

static bool png_read_bytes(png_session_t *s, void *out, size_t bytes)
{
    if (bytes > s->length - s->position) { s->error = ESP_FAIL; return false; }
    int64_t start = esp_timer_get_time();
    if (s->file) {
        if (fread(out, 1, bytes, s->file) != bytes) { s->error = ESP_FAIL; return false; }
    } else memcpy(out, s->bytes + s->position, bytes);
    s->position += bytes;
    s->read_us += esp_timer_get_time() - start;
    return true;
}

static bool png_rewind(png_session_t *s)
{
    if (s->file && fseek(s->file, 0, SEEK_SET)) return false;
    s->position = 0;
    return true;
}

#if defined(CONFIG_MIAOOAIM_PNG_OFFICIAL)
typedef union { max_align_t alignment; size_t bytes; } png_allocation_t;
static png_voidp official_alloc(png_structp png, png_alloc_size_t size)
{
    png_session_t *s = png_get_mem_ptr(png);
    if (size > SIZE_MAX - sizeof(png_allocation_t)) { s->error = ESP_ERR_NO_MEM; return NULL; }
    png_allocation_t *p = png_buffer(sizeof(*p) + size);
    if (!p) { s->error = ESP_ERR_NO_MEM; return NULL; }
    p->bytes = size;
    s->live += size;
    if (s->live > s->peak) s->peak = s->live;
    return p + 1;
}
static void official_free(png_structp png, png_voidp ptr)
{
    if (!ptr) return;
    png_session_t *s = png_get_mem_ptr(png);
    png_allocation_t *p = (png_allocation_t *)ptr - 1;
    s->live -= p->bytes;
    free(p);
}
static void official_error(png_structp png, png_const_charp message)
{
    (void)message;
    png_session_t *s = png_get_error_ptr(png);
    if (s->error == ESP_OK) s->error = ESP_FAIL;
    png_longjmp(png, 1);
}
static void official_warning(png_structp png, png_const_charp message)
{
    (void)message;
    png_session_t *s = png_get_error_ptr(png);
    /* Do not leave a recovered optional allocation failure masking a later CRC error. */
    if (s->error == ESP_ERR_NO_MEM) png_longjmp(png, 1);
}
static void official_read(png_structp png, png_bytep buffer, png_size_t bytes)
{
    png_session_t *s = png_get_io_ptr(png);
    if (!png_read_bytes(s, buffer, bytes)) png_error(png, "short input");
}

static esp_err_t png_official(png_session_t *s, unsigned nw, unsigned nh,
                              image_png_row_fn callback, void *context,
                              image_png_output_t *out, image_decode_stats_t *stats)
{
    s->png = png_create_read_struct_2(PNG_LIBPNG_VER_STRING, s, official_error,
                                    official_warning, s, official_alloc, official_free);
    if (!s->png) return ESP_ERR_NO_MEM;
    /* All cleanup state is heap-backed: longjmp must not invalidate local owners. */
    if (setjmp(png_jmpbuf(s->png))) return s->error;
    s->info = png_create_info_struct(s->png);
    if (!s->info) return ESP_ERR_NO_MEM;
    png_set_read_fn(s->png, s, official_read);
    png_set_user_limits(s->png, IMAGE_PNG_MAX_SIDE, IMAGE_PNG_MAX_SIDE);
    png_set_chunk_malloc_max(s->png, IMAGE_PNG_MAX_BYTES);
    png_set_chunk_cache_max(s->png, 128);
    png_set_crc_action(s->png, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
    png_read_info(s->png, s->info);
    int color = png_get_color_type(s->png, s->info);
    int depth = png_get_bit_depth(s->png, s->info);
    if (depth == 16) png_set_strip_16(s->png);
    if (color == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(s->png);
    if (color == PNG_COLOR_TYPE_GRAY && depth < 8) png_set_expand_gray_1_2_4_to_8(s->png);
    bool transparency = png_get_valid(s->png, s->info, PNG_INFO_tRNS) != 0;
    if (transparency) png_set_tRNS_to_alpha(s->png);
    if (color == PNG_COLOR_TYPE_GRAY || color == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(s->png);
    if (!(color & PNG_COLOR_MASK_ALPHA) && !transparency) png_set_add_alpha(s->png, 255, PNG_FILLER_AFTER);
    int passes = png_set_interlace_handling(s->png);
    png_read_update_info(s->png, s->info);
    if (png_get_rowbytes(s->png, s->info) != (size_t)out->width * 4) return ESP_FAIL;
    bool rows = callback && out->depth == 8 && !out->interlace && out->width == nw && out->height == nh;
    size_t bytes = (size_t)out->width * 4 * (rows ? 1 : out->height);
    s->pixels = png_buffer(bytes);
    if (!s->pixels) return ESP_ERR_NO_MEM;
    memset(s->pixels, 0, bytes);
    if (s->live + bytes > s->peak) s->peak = s->live + bytes;
    s->live += bytes;
    stats->full_rgba |= !rows;
    esp_err_t row_result = ESP_OK;
    for (int pass = 0; pass < passes; ++pass) {
        for (unsigned y = 0; y < out->height; ++y) {
            uint8_t *line = s->pixels + (rows ? 0 : (size_t)y * out->width * 4);
            png_read_row(s->png, line, NULL);
            if (rows && row_result == ESP_OK) {
                int64_t start = esp_timer_get_time();
                row_result = callback(context, line, y);
                stats->pack_us += esp_timer_get_time() - start;
            }
        }
    }
    /* Even rejected row content must finish CRC/IEND validation before a retry. */
    png_read_end(s->png, s->info);
    if (row_result != ESP_OK) return row_result;
    if (!rows) { out->rgba = s->pixels; s->pixels = NULL; }
    return ESP_OK;
}
#endif

static esp_err_t png_open_header(png_session_t *s, const image_png_source_t *source,
                                  image_png_output_t *out)
{
    s->bytes = source->data; s->length = source->length;
    if (source->path) {
        struct stat st;
        if (stat(source->path, &st) || st.st_size <= 0) return ESP_FAIL;
        if ((uint64_t)st.st_size > IMAGE_PNG_MAX_BYTES) return ESP_ERR_INVALID_SIZE;
        s->length = (size_t)st.st_size;
        s->file = fopen(source->path, "rb");
        if (!s->file) return ESP_FAIL;
    }
    if (s->length > IMAGE_PNG_MAX_BYTES) return ESP_ERR_INVALID_SIZE;
    uint8_t header[33];
    if (!png_read_bytes(s, header, sizeof(header))) return ESP_FAIL;
    LodePNGState info;
    lodepng_state_init(&info);
    unsigned code = lodepng_inspect(&out->width, &out->height, &info, header, sizeof(header));
    out->depth = info.info_png.color.bitdepth;
    out->interlace = info.info_png.interlace_method;
    lodepng_state_cleanup(&info);
    if (code) return ESP_FAIL;
    /* Private ancillary msPG immediately after IHDR, including its CRC.
     * Ordinary PNGs, even with identical colors, keep their display mode. */
    static const uint8_t bwr_v1[]={0,0,0,2,'m','s','P','G',1,1,0x6b,0x1e,0xb2,0x08};
    static const uint8_t bwr[]={0,0,0,2,'m','s','P','G',1,2,0xf2,0x17,0xe3,0xb2};
    static const uint8_t hink[]={0,0,0,2,'m','s','P','G',2,2,0xd9,0x3a,0xb0,0x71};
    static const uint8_t portrait[]={0,0,0,2,'m','s','P','G',2,3,0xae,0x3d,0x80,0xe7};
    static const uint8_t jd37[]={0,0,0,2,'m','s','P','G',3,1,0x59,0x28,0xd0,0x8a};
    bool bwr_size=out->width==400 && out->height==300;
    bool hink_size=out->width==648 && out->height==480;
    if (s->length-s->position>=sizeof bwr) {
        uint8_t next[sizeof bwr];
        if (!png_read_bytes(s,next,sizeof next)) return ESP_FAIL;
        if (!memcmp(next,jd37,9)) {
            if (!bwr_size) return ESP_ERR_INVALID_SIZE;
            if (memcmp(next,jd37,sizeof next)) return ESP_ERR_INVALID_ARG;
            out->photo_profile=IMAGE_PNG_PHOTO_JD37_TONE16;
        }
        if (bwr_size && !memcmp(next,bwr_v1,sizeof next)) out->photo_profile=IMAGE_PNG_PHOTO_BWR_V1;
        if (bwr_size && !memcmp(next,bwr,sizeof next)) out->photo_profile=IMAGE_PNG_PHOTO_BWR_V2;
        if (hink_size && !memcmp(next,hink,sizeof next)) out->photo_profile=IMAGE_PNG_PHOTO_HINK_GRAY_V2;
        if (hink_size && !memcmp(next,portrait,sizeof next)) out->photo_profile=IMAGE_PNG_PHOTO_HINK_PORTRAIT;
    }
    if (!out->width || !out->height || out->width > IMAGE_PNG_MAX_SIDE || out->height > IMAGE_PNG_MAX_SIDE ||
        (uint64_t)out->width * out->height > IMAGE_PNG_MAX_PIXELS) return ESP_ERR_INVALID_SIZE;
    return png_rewind(s) ? ESP_OK : ESP_FAIL;
}

int image_png_bwr_photo_code(const uint8_t rgba[4])
{
    static const uint8_t colors[16][3] = {
        {255,255,255},{219,219,219},{182,182,182},{146,146,146},{109,109,109},{73,73,73},{36,36,36},{0,0,0},
        {255,255,255},{246,227,225},{237,198,194},{228,170,164},{219,142,134},{210,114,104},{201,85,73},{192,57,43}
    };
    bool red = rgba[0] != rgba[1];
    unsigned range = red ? 198 : 255;
    unsigned code = ((255 - rgba[1]) * 7 + range / 2) / range + (red ? 8 : 0);
    return rgba[3] == 255 && code < 16 && !memcmp(colors[code], rgba, 3) ? (int)code : -1;
}

int image_png_jd37_tone16_code(const uint8_t rgba[4])
{
    static const uint8_t colors[][3] = {
#include "jd37_photo_palette.inc"
    };
    _Static_assert(sizeof colors == 64 * 3, "Incomplete JD37 L04 photo palette");
    if (rgba[3] != 255) return -1;
    for (unsigned i = 0; i < 64; ++i)
        if (colors[i][0] == rgba[0] && colors[i][1] == rgba[1] && colors[i][2] == rgba[2])
            return (int)i;
    return -1;
}

esp_err_t image_png_probe(const image_png_source_t *source, image_png_output_t *out)
{
    if (!source || !out || (!!source->path == !!source->data)) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    png_session_t session = {0};
    esp_err_t result = png_open_header(&session, source, out);
    if (session.file && fclose(session.file)) result = ESP_FAIL;
    return result;
}

esp_err_t image_png_decode(const image_png_source_t *source, bool official,
                          unsigned native_width, unsigned native_height,
                          image_png_row_fn row, void *context,
                          image_png_output_t *out, image_decode_stats_t *stats)
{
    if (!source || !out || !stats || (!!source->path == !!source->data)) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    png_session_t *s = calloc(1, sizeof(*s));
    if (!s) return ESP_ERR_NO_MEM;
    esp_err_t result = ESP_FAIL;
    int64_t start = esp_timer_get_time(), old_pack = stats->pack_us;
    result = png_open_header(s, source, out);
    if (result != ESP_OK) goto done;
    result = ESP_FAIL;
    stats->decode_count++;
    if (official) {
        stats->backend = "libpng";
#if defined(CONFIG_MIAOOAIM_PNG_OFFICIAL)
        result = png_official(s, native_width, native_height, row, context, out, stats);
#else
        result = ESP_ERR_NOT_SUPPORTED;
#endif
    } else {
        stats->backend = "lodepng";
        const uint8_t *bytes = s->bytes;
        if (s->file) {
            s->pixels = png_buffer(s->length);
            if (!s->pixels) { result = ESP_ERR_NO_MEM; goto done; }
            if (!png_read_bytes(s, s->pixels, s->length)) goto done;
            bytes = s->pixels;
        }
        unsigned error = lodepng_decode32(&out->rgba, &out->width, &out->height, bytes, s->length);
        stats->full_rgba = true;
        s->peak = (size_t)out->width * out->height * 4 + (s->file ? s->length : 0);
        result = error == 83 ? ESP_ERR_NO_MEM : error ? ESP_FAIL : ESP_OK;
    }
done:
#if defined(CONFIG_MIAOOAIM_PNG_OFFICIAL)
    if (s->png) png_destroy_read_struct(&s->png, s->info ? &s->info : NULL, NULL);
#else
    (void)native_width; (void)native_height; (void)row; (void)context;
#endif
    if (s->file && fclose(s->file) != 0) result = ESP_FAIL;
    free(s->pixels);
    if (result != ESP_OK) { free(out->rgba); out->rgba = NULL; }
    if (s->peak > stats->tracked_peak_bytes) stats->tracked_peak_bytes = s->peak;
    stats->read_us += s->read_us;
    stats->decode_us += esp_timer_get_time() - start - s->read_us - (stats->pack_us - old_pack);
    free(s);
    return result;
}
