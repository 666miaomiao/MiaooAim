#pragma once

#include <stddef.h>
#include <stdint.h>

/* Small transparent ink shapes shared by the framebuffer and almanac scene. */
typedef struct {
    uint8_t x, y, w, h;
} calendar_mark_rect_t;

typedef struct {
    const calendar_mark_rect_t *rects;
    size_t count;
} calendar_mark_t;

/* A bound calendar page, 16 x 16. */
static const calendar_mark_rect_t calendar_page_rects[] = {
    {3,0,2,4}, {11,0,2,4}, {0,3,16,3}, {0,6,2,8}, {14,6,2,8},
    {1,14,14,2}, {4,8,3,2}, {9,8,3,2}, {4,11,3,2}
};

/* A fixed crescent for lunar dates, 12 x 13. */
static const calendar_mark_rect_t calendar_moon_rects[] = {
    {5,0,4,1}, {3,1,4,2}, {1,3,4,2}, {0,5,4,3}, {1,8,4,2},
    {2,10,5,1}, {10,9,2,2}, {3,11,8,1}, {5,12,5,1}
};

/* A leaf with a diagonal unpainted vein, 13 x 14. */
static const calendar_mark_rect_t calendar_leaf_rects[] = {
    {9,0,4,2}, {5,2,8,2}, {3,4,5,2}, {10,4,3,2}, {2,6,4,2},
    {8,6,4,2}, {1,8,3,2}, {6,8,5,2}, {4,10,5,2}, {1,12,3,2}
};

#define CALENDAR_MARK(rects) { (rects), sizeof(rects) / sizeof((rects)[0]) }
static const calendar_mark_t calendar_page_mark = CALENDAR_MARK(calendar_page_rects);
static const calendar_mark_t calendar_moon_mark = CALENDAR_MARK(calendar_moon_rects);
static const calendar_mark_t calendar_leaf_mark = CALENDAR_MARK(calendar_leaf_rects);
#undef CALENDAR_MARK
