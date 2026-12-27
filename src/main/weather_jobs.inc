/* Private weather request lifecycle. Event bits notify the task/waiter.
 * Job state owns admission and results, including when a waiter times out. */
typedef struct {
    EventBits_t request_bit;
    EventBits_t done_bit;
    uint32_t generation;
    unsigned epoch;
    esp_err_t result;
    bool inflight;
    bool has_waiter;
} weather_job_t;

static portMUX_TYPE s_jobs_mux = portMUX_INITIALIZER_UNLOCKED;
static weather_job_t s_fullpage_job = {
    .request_bit = BIT_FULLPAGE_REQUEST,
    .done_bit = BIT_FULLPAGE_DONE,
};
static weather_job_t s_cache_job = {
    .request_bit = BIT_CACHE_REQUEST,
    .done_bit = BIT_CACHE_DONE,
};

static esp_err_t weather_job_submit(weather_job_t *job, uint32_t *ticket)
{
    if (!s_event || (job == &s_fullpage_job && !epd_is_ready()))
        return ESP_ERR_INVALID_STATE;

    weather_config_t cfg;
    weather_config_snapshot(&cfg);
    if ((job == &s_fullpage_job && !cfg.enabled) || !weather_config_has_api(&cfg))
        return ESP_ERR_INVALID_STATE;

    unsigned epoch = display_mode_render_epoch();
    portENTER_CRITICAL(&s_jobs_mux);
    if (job->inflight || job->has_waiter) {
        portEXIT_CRITICAL(&s_jobs_mux);
        return ESP_ERR_INVALID_STATE;
    }
    if (++job->generation == 0)
        ++job->generation;
    job->epoch = epoch;
    job->inflight = true;
    job->has_waiter = ticket != NULL;
    if (ticket)
        *ticket = job->generation;
    portEXIT_CRITICAL(&s_jobs_mux);

    xEventGroupClearBits(s_event, job->done_bit);
    xEventGroupSetBits(s_event, job->request_bit);
    return ESP_OK;
}

static esp_err_t weather_job_wait(weather_job_t *job, uint32_t ticket, uint32_t timeout_ms)
{
    const int64_t deadline_us = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    for (;;) {
        const int64_t remaining_us = deadline_us - esp_timer_get_time();
        portENTER_CRITICAL(&s_jobs_mux);
        if (job->generation != ticket || !job->has_waiter) {
            portEXIT_CRITICAL(&s_jobs_mux);
            return ESP_ERR_INVALID_STATE;
        }
        const bool done = !job->inflight;
        if (done || remaining_us <= 0) {
            esp_err_t result = done ? job->result : ESP_ERR_TIMEOUT;
            /* Timeout detaches only the waiter. The weather task still owns
             * the running job and will release its slot on completion. */
            job->has_waiter = false;
            portEXIT_CRITICAL(&s_jobs_mux);
            return result;
        }
        portEXIT_CRITICAL(&s_jobs_mux);

        TickType_t wait_ticks = pdMS_TO_TICKS((uint32_t)((remaining_us + 999) / 1000));
        xEventGroupWaitBits(s_event, job->done_bit, pdTRUE, pdFALSE,
                            wait_ticks > 0 ? wait_ticks : 1);
    }
}

static void weather_job_run(weather_job_t *job)
{
    const bool fullpage = job == &s_fullpage_job;
    portENTER_CRITICAL(&s_jobs_mux);
    unsigned epoch = job->epoch;
    uint32_t generation = job->generation;
    bool inflight = job->inflight;
    portEXIT_CRITICAL(&s_jobs_mux);
    if (!inflight)
        return;

    weather_config_t cfg;
    weather_config_snapshot(&cfg);
    esp_err_t err = weather_config_has_api(&cfg) && (!fullpage || (cfg.enabled && epoch))
        ? weather_fetch_and_display_impl(fullpage, false, epoch, !fullpage)
        : ESP_ERR_INVALID_STATE;

    portENTER_CRITICAL(&s_jobs_mux);
    bool notify = job->generation == generation && job->inflight;
    if (notify) {
        /* Preserve the public async API's success/failure result mapping. */
        job->result = err == ESP_OK ? ESP_OK : ESP_FAIL;
        job->inflight = false;
        notify = job->has_waiter;
    }
    portEXIT_CRITICAL(&s_jobs_mux);
    if (notify)
        xEventGroupSetBits(s_event, job->done_bit);
}

esp_err_t weather_request_fullscreen_fetch(void)
{
    return weather_job_submit(&s_fullpage_job, NULL);
}

static esp_err_t weather_request_and_wait(weather_job_t *job, uint32_t timeout_ms)
{
    uint32_t ticket;
    esp_err_t err = weather_job_submit(job, &ticket);
    return err == ESP_OK ? weather_job_wait(job, ticket, timeout_ms) : err;
}

esp_err_t weather_request_fullscreen_fetch_wait(uint32_t timeout_ms)
{
    return weather_request_and_wait(&s_fullpage_job, timeout_ms);
}

esp_err_t weather_request_cache_fetch_wait(uint32_t timeout_ms)
{
    return weather_request_and_wait(&s_cache_job, timeout_ms);
}
