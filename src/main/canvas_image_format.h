#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The optional CIM1 suffix follows the complete legacy planes. Samples are
 * packed continuously, high nibble first, with no padding between rows. */
enum {
    CANVAS_PHOTO_NONE,
    CANVAS_PHOTO_ID26,
    CANVAS_PHOTO_ID61_V2,
    CANVAS_PHOTO_ID61_PORTRAIT,
    CANVAS_PHOTO_BWR_V1,
    CANVAS_PHOTO_BWR_V2,
};

typedef struct {
    unsigned width, height, stride, flags, kind;
    size_t plane_size, planes_offset, photo_offset;
} canvas_image_info_t;

static inline bool canvas_image_read_info(FILE *f, canvas_image_info_t *info)
{
    uint8_t h[8], tail[5];
    if (fseek(f, 0, SEEK_END) != 0) return false;
    long size = ftell(f);
    if (size < 5 || fseek(f, 0, SEEK_SET) || fread(h, 1, 4, f) != 4) return false;
    *info = (canvas_image_info_t){
        .width = h[0] | ((unsigned)h[1] << 8), .height = h[2] | ((unsigned)h[3] << 8), .planes_offset = 4};
    if (!info->width || !info->height || info->width > 1024 || info->height > 1024) return false;
    info->stride = (info->width + 7) / 8;
    info->plane_size = (size_t)info->stride * info->height;
    const size_t mono_end = 4 + info->plane_size;
    const size_t photo_size = ((size_t)info->width * info->height + 1) / 2;
    if ((size_t)size == mono_end) return true; /* The first two mask bytes can themselves be BW. */
    if ((size_t)size == mono_end + sizeof(tail) + photo_size && !fseek(f, (long)mono_end, SEEK_SET) &&
        fread(tail, 1, sizeof(tail), f) == sizeof(tail) && !memcmp(tail, "CIM1", 4) &&
        tail[4] >= CANVAS_PHOTO_ID26 && tail[4] <= CANVAS_PHOTO_BWR_V2) {
        info->photo_offset = mono_end + sizeof(tail);
    } else {
        if (fseek(f, 4, SEEK_SET) || fread(h + 4, 1, 4, f) != 4 || h[4] != 'B' || h[5] != 'W' ||
            (h[6] & ~3) || h[7])
            return false;
        info->flags = h[6];
        unsigned planes = 1 + !!(info->flags & 1) + !!(info->flags & 2);
        info->planes_offset = 8;
        size_t end = 8 + info->plane_size * planes;
        if ((size_t)size == end) return true;
        if ((size_t)size != end + sizeof(tail) + photo_size || fseek(f, (long)end, SEEK_SET) ||
            fread(tail, 1, sizeof(tail), f) != sizeof(tail) || memcmp(tail, "CIM1", 4))
            return false;
        info->photo_offset = end + sizeof(tail);
    }
    info->kind = tail[4];
    return info->kind >= CANVAS_PHOTO_ID26 && info->kind <= CANVAS_PHOTO_BWR_V2;
}
