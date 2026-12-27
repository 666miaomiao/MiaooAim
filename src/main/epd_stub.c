/**
 * E-paper compatibility entry point.
 * Implementation layout: main/epd/. Public API: epd.h.
 * All private modules form one translation unit; do not add .inc files to SRCS.
 * Catalog: config/panels.json; maintenance: docs/epd-maintenance.md.
 */
#include "epd/epd_internal.h"
#include "epd/state.inc"
#include "epd/catalog.inc"
#include "epd/config.inc"
#include "epd/transport.inc"
#include "epd/packing.inc"
#include "epd/drivers/common.inc"
#include "epd/drivers/ssd16xx.inc"
#include "epd/drivers/hink_e0154a05.inc"
#include "epd/drivers/hink_e037a16.inc"
#include "epd/drivers/yms037_bwr.inc"
#include "epd/drivers/e029a01.inc"
#include "epd/drivers/p426010_partial.inc"
#include "epd/drivers/miaoyue_ssd1677.inc"
#include "epd/drivers/uc81xx.inc"
#include "epd/drivers/el057td1.inc"
#include "epd/drivers/jd79xx.inc"
#include "epd/drivers/e6.inc"
#include "epd/drivers/acep7.inc"
#include "epd/drivers/atc_solum.inc"
#include "epd/runtime.inc"
#include "epd/diagnostics.inc"
