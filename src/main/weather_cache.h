#pragma once
#include "weather.h"

/* Caller holds weather's config critical section (or runs before task startup).
 * No network, NVS, allocation or rendering occurs in these functions. */
bool weather_source_matches(const weather_config_t *a, const weather_config_t *b);
void weather_cache_reset(void);
void weather_cache_publish(const weather_config_t *source, const weather_data_t *data,
                           int64_t fetched_us);
bool weather_cache_matches(const weather_config_t *source);
bool weather_cache_is_fresh(const weather_config_t *source, int64_t now_us, int64_t ttl_us);
void weather_cache_read(const weather_config_t *source, weather_data_t *out);
void weather_cache_summary(const weather_config_t *source, weather_summary_t *out);
