#pragma once
#include <stdint.h>
typedef unsigned int UINT;
typedef uint8_t BYTE;
typedef struct { void *device; unsigned width, height; } JDEC;
typedef struct { unsigned left, right, top, bottom; } JRECT;
typedef enum { JDR_OK, JDR_FMT1, JDR_FMT3 } JRESULT;
#ifdef CONFIG_MIAOOAIM_JPEG_OFFICIAL
JRESULT host_jd_prepare(JDEC *, UINT (*)(JDEC *, BYTE *, UINT), void *, UINT, void *);
JRESULT host_jd_decomp(JDEC *, UINT (*)(JDEC *, void *, JRECT *), BYTE);
#define jd_prepare host_jd_prepare
#define jd_decomp host_jd_decomp
#else
static inline JRESULT jd_prepare(JDEC *jd, UINT (*input)(JDEC *, BYTE *, UINT),
                                 void *pool, UINT size, void *device)
{
    (void)jd; (void)input; (void)pool; (void)size; (void)device;
    return JDR_FMT1;
}
static inline JRESULT jd_decomp(JDEC *jd, UINT (*output)(JDEC *, void *, JRECT *), BYTE scale)
{ (void)jd; (void)output; (void)scale; return JDR_FMT1; }
#endif
