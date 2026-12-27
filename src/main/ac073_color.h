#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <limits.h>

/* Semantic RGB order matches the e7 HTTP contract; wire codes are a separate map. */
static const uint8_t ac073_rgb[7][3] = {
    {0,0,0}, {255,255,255}, {255,0,0}, {255,255,0},
    {0,0,255}, {0,255,0}, {255,128,0}
};

static inline int ac073_exact(int r, int g, int b, bool legacy)
{
    for (int i=0;i<7;++i)
        if (r==ac073_rgb[i][0] && g==ac073_rgb[i][1] && b==ac073_rgb[i][2]) return i;
    if (legacy) {
        static const uint8_t old[8][3] = {
            {196,36,28},{255,232,0},{20,80,185},{40,150,90},
            {192,35,42},{242,197,35},{28,79,165},{34,120,65}
        };
        for (int i=0;i<8;++i)
            if (r==old[i][0] && g==old[i][1] && b==old[i][2]) return i%4+2;
    }
    return -1;
}

static inline bool ac073_neutral(int r, int g, int b)
{
    int high=r>g?r:g, low=r<g?r:g;
    if (b>high) high=b;
    if (b<low) low=b;
    int chroma=high-low;
    return chroma==0 || (chroma<=16 && chroma*5<=high*2);
}

static inline unsigned ac073_nearest(const int target[3], bool neutral)
{
    unsigned best=0;
    int distance=INT_MAX;
    for (unsigned k=0;k<(neutral?2u:7u);++k) {
        int error=0;
        for (int c=0;c<3;++c) { int d=target[c]-ac073_rgb[k][c]*16; error+=d*d; }
        if (error<distance) { distance=error; best=k; }
    }
    return best;
}

static inline void ac073_set_pixel(uint8_t *const planes[6], size_t offset,
                                   uint8_t bit, unsigned ink)
{
    if (ink==0) planes[0][offset]&=(uint8_t)~bit;
    else planes[0][offset]|=bit;
    for (unsigned p=1;p<6;++p) if (planes[p]) {
        if (ink==p+1) planes[p][offset]|=bit;
        else planes[p][offset]&=(uint8_t)~bit;
    }
}
