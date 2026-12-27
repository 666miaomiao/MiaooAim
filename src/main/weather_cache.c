#include "weather_cache.h"
#include <string.h>

static weather_config_t s_source;
static weather_data_t s_published;
static int64_t s_fetched_us;

bool weather_source_matches(const weather_config_t *a, const weather_config_t *b)
{
    if (!a || !b || a->provider != b->provider || strcmp(a->city_name, b->city_name)) return false;
    if (a->provider == WEATHER_PROVIDER_QWEATHER)
        return !strcmp(a->api_host, b->api_host) && !strcmp(a->location, b->location) && !strcmp(a->api_key, b->api_key);
    return !a->location[0] || !b->location[0] || !strcmp(a->location, b->location);
}

void weather_cache_reset(void)
{
    memset(&s_source, 0, sizeof(s_source));
    memset(&s_published, 0, sizeof(s_published));
    s_fetched_us = 0;
}

void weather_cache_publish(const weather_config_t *source, const weather_data_t *data,
                           int64_t fetched_us)
{
    s_source = *source;
    s_published = *data;
    s_fetched_us = fetched_us;
}

bool weather_cache_matches(const weather_config_t *source)
{
    return s_published.valid && (!source || weather_source_matches(source, &s_source));
}

bool weather_cache_is_fresh(const weather_config_t *source, int64_t now_us, int64_t ttl_us)
{
    return weather_cache_matches(source) && s_fetched_us > 0 && now_us >= s_fetched_us &&
           now_us - s_fetched_us < ttl_us;
}

void weather_cache_read(const weather_config_t *source, weather_data_t *out)
{
    if (!out) return;
    if (weather_cache_matches(source)) *out = s_published;
    else memset(out, 0, sizeof(*out));
}

void weather_cache_summary(const weather_config_t *source, weather_summary_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!weather_cache_matches(source)) return;
    out->now = s_published.now;
    memcpy(out->daily, s_published.daily, sizeof(out->daily));
    out->daily_count = s_published.daily_count;
    memcpy(out->update_time, s_published.update_time, sizeof(out->update_time));
    out->valid = true;
}
