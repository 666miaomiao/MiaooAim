/* Private EPD implementation: packing. Single translation unit; preserve model-specific sequences. */
static bool plane_region_is_clear(const uint8_t *data,
                                  const epd_dirty_rect_t *rect)
{
    if (!data)
        return true;
    const int rb = epd_width() / 8;
    const int x_byte = rect->x / 8;
    const int row_bytes = rect->w / 8;
    for (int y = 0; y < rect->h; y++) {
        size_t offset = (size_t)(rect->y + y) * (size_t)rb + (size_t)x_byte;
        for (int i = 0; i < row_bytes; i++) {
            if (data[offset + (size_t)i] != 0x00)
                return false;
        }
    }
    return true;
}


static esp_err_t panel_write_plane(uint8_t cmd, const uint8_t *data, uint8_t fill, bool invert, int pb)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *buf = NULL;

    EPD_TRY(epd_cmd(cmd));
    if (data && !invert) {
        EPD_TRY(epd_bulk(data, (size_t)pb));
        return ESP_OK;
    }
    if (!data) {
        EPD_TRY(epd_fill(fill, (size_t)pb));
        return ESP_OK;
    }

    buf = heap_caps_malloc(EPD_FILL_CHUNK, MALLOC_CAP_DMA);
    if (!buf) {
        ESP_LOGE(TAG, "invert plane: DMA malloc failed");
        return epd_failure(ESP_ERR_NO_MEM);
    }
    size_t offset = 0;
    while (offset < (size_t)pb) {
        size_t n = ((size_t)pb - offset > EPD_FILL_CHUNK) ? EPD_FILL_CHUNK : ((size_t)pb - offset);
        for (size_t i = 0; i < n; i++)
            buf[i] = (uint8_t)~data[offset + i];
        EPD_TRY(epd_bulk(buf, n));
        offset += n;
    }
    free(buf);
    buf = NULL;

    return ESP_OK;

epd_fail:
    free(buf);
    return epd_failure(epd_err);
}


static uint8_t plane_byte_or_fill(const uint8_t *data, size_t index, uint8_t fill)
{
    return data ? data[index] : fill;
}


static bool plane_bit_set(uint8_t byte, int bit)
{
    return (byte & (uint8_t)(0x80u >> bit)) != 0;
}


static esp_err_t panel_write_dualssd_plane(uint8_t cmd, const uint8_t *data,
                                      uint8_t fill, bool right_half)
{
    esp_err_t epd_err = ESP_OK;
    int rb = epd_width() / 8;
    int len = rb / 2 + 1;
    int start = right_half ? rb / 2 : 0;
    int H = epd_height();

    if (len <= 0 || len > 128) {
        ESP_LOGE(TAG, "dual SSD unsupported row split: rb=%d len=%d", rb, len);
        return epd_failure(ESP_ERR_INVALID_SIZE);
    }

    uint8_t line[128];
    EPD_TRY(epd_cmd(cmd));
    for (int y = 0; y < H; y++) {
        const size_t row = (size_t)y * (size_t)rb;
        for (int i = 0; i < len; i++)
            line[i] = plane_byte_or_fill(data, row + (size_t)start + (size_t)i, fill);
        EPD_TRY(epd_bulk(line, (size_t)len));
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t panel_write_dualssd_data(const uint8_t *bw, const uint8_t *red,
                                     uint8_t bw_fill, uint8_t red_fill)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();

    EPD_TRY(panel_write_dualssd_plane(0x24, bw, bw_fill, true));
    if (d->has_red)
        EPD_TRY(panel_write_dualssd_plane(0x26, red, red_fill, true));
    EPD_TRY(panel_write_dualssd_plane(0xA4, bw, bw_fill, false));
    if (d->has_red)
        EPD_TRY(panel_write_dualssd_plane(0xA6, red, red_fill, false));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static void uc8159_interleave_color(uint8_t *dst, uint8_t bw, uint8_t red)
{
    for (int pair = 0; pair < 4; pair++) {
        int bit0 = pair * 2;
        int bit1 = bit0 + 1;
        uint8_t out = 0;
        bool r0 = plane_bit_set(red, bit0);
        bool b0 = !plane_bit_set(bw, bit0);
        bool r1 = plane_bit_set(red, bit1);
        bool b1 = !plane_bit_set(bw, bit1);

        out |= (uint8_t)((r0 ? 0x04 : (b0 ? 0x00 : 0x03)) << 4);
        out |= (uint8_t)(r1 ? 0x04 : (b1 ? 0x00 : 0x03));
        *dst++ = out;
    }
}


static esp_err_t uc8159_data_stop(void)
{
    esp_err_t epd_err = ESP_OK;
    /* The pinned Waveshare 7in5 V1 sequence goes directly from RAM to DRF. */
    if (panel_is_visionpeak_wf0750())
        return ESP_OK;
    if (s_panel == EPD_PANEL_ED057TC1_BWY)
        EPD_TRY(epd_wait_ready("data-ready", false));
    EPD_TRY(epd_cmd(0x11));
    if (s_panel == EPD_PANEL_ED057TC1_BWY) {
        /* IL0371 DSP/DRF require idle. This polls BUSY, not DATA_FLAG readback. */
        delay_ms_minimum(100);
        EPD_TRY(epd_wait_ready("data-stop", true));
        ESP_LOGI(TAG, "ED057TC1 frame transfer complete: 134400 bytes, data_stop=0x11; DATA_FLAG not read back");
    }
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t panel_write_uc8159_interleaved(const uint8_t *bw, const uint8_t *red,
                                           uint8_t bw_fill, uint8_t red_fill)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;

    const bool use_red = panel_desc()->has_red || s_panel == EPD_PANEL_ED057TC1_BWY;
    int rb = epd_width() / 8;
    int H = epd_height();
    line = heap_caps_malloc((size_t)rb * 4u, MALLOC_CAP_DMA);
    if (!line) {
        ESP_LOGE(TAG, "UC8159 line DMA malloc failed");
        return epd_failure(ESP_ERR_NO_MEM);
    }

    EPD_TRY(epd_cmd(0x10));
    for (int y = 0; y < H; y++) {
        const size_t row = (size_t)y * (size_t)rb;
        for (int x = 0; x < rb; x++) {
            uint8_t b = plane_byte_or_fill(bw, row + (size_t)x, bw_fill);
            uint8_t r = use_red
                            ? plane_byte_or_fill(red, row + (size_t)x, red_fill)
                            : 0x00;
            uc8159_interleave_color(line + (size_t)x * 4u, b, r);
        }
        EPD_TRY(epd_bulk(line, (size_t)rb * 4u));
    }
    free(line);
    line = NULL;
    EPD_TRY(uc8159_data_stop());

    return ESP_OK;

epd_fail:
    free(line);
    return epd_failure(epd_err);
}


static uint8_t jd796xx_pack4(uint8_t bw, uint8_t red, uint8_t yellow, int start_bit)
{
    uint8_t out = 0;
    for (int i = 0; i < 4; i++) {
        int bit = start_bit + i;
        uint8_t px = 0x01; /* white, matching the reference clear pattern 0x55 */
        if (!plane_bit_set(bw, bit))
            px = 0x00;     /* black */
        else if (plane_bit_set(yellow, bit))
            px = 0x02;     /* yellow */
        else if (plane_bit_set(red, bit))
            px = 0x03;     /* red */
        out = (uint8_t)((out << 2) | px);
    }
    return out;
}


static esp_err_t panel_write_bwry_2bpp_cmd(uint8_t data_cmd,
                                      const uint8_t *bw, const uint8_t *red,
                                      const uint8_t *yellow,
                                      uint8_t bw_fill, uint8_t red_fill,
                                      uint8_t yellow_fill)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;

    int rb = epd_width() / 8;
    bool a0 = s_panel == EPD_PANEL_HUAWEI_398_A0_BWRY;
    int H = a0 ? 600 : epd_height();
    line = heap_caps_malloc((size_t)rb * 2u, MALLOC_CAP_DMA);
    if (!line) {
        ESP_LOGE(TAG, "BWRY 2bpp line DMA malloc failed");
        return epd_failure(ESP_ERR_NO_MEM);
    }

    EPD_TRY(epd_cmd(data_cmd));
    for (int y = 0; y < H; y++) {
        int source_y = a0 ? huawei_398_a0_source_row(y) : y;
        if (source_y < 0) {
            memset(line, 0x55, (size_t)rb * 2u);
            EPD_TRY(epd_bulk(line, (size_t)rb * 2u));
            continue;
        }
        const size_t row = (size_t)source_y * (size_t)rb;
        for (int x = 0; x < rb; x++) {
            uint8_t b = plane_byte_or_fill(bw, row + (size_t)x, bw_fill);
            uint8_t r = plane_byte_or_fill(red, row + (size_t)x, red_fill);
            uint8_t yel = plane_byte_or_fill(yellow, row + (size_t)x, yellow_fill);
            line[(size_t)x * 2u] = jd796xx_pack4(b, r, yel, 0);
            line[(size_t)x * 2u + 1u] = jd796xx_pack4(b, r, yel, 4);
        }
        if (a0)
            huawei_398_a0_mirror_row(line, (size_t)rb * 2u);
        EPD_TRY(epd_bulk(line, (size_t)rb * 2u));
    }
    free(line);
    line = NULL;
    if (s_panel == EPD_PANEL_HUAWEI_398_A1_202511_BWRY)
        ESP_LOGI(TAG, "A1-202511 0x%02X SPI send complete: %d rows x %d bytes = %d",
                 data_cmd, H, rb * 2, H * rb * 2);
    if (a0)
        ESP_LOGW(TAG, "A0 mapped image v2 0x%02X sent: 2x276 image + 2x24 padding rows = %d bytes mirror-x=1",
                 data_cmd, H * rb * 2);

    return ESP_OK;

epd_fail:
    free(line);
    return epd_failure(epd_err);
}


static esp_err_t panel_write_jd796xx_2bpp(const uint8_t *bw, const uint8_t *red,
                                     const uint8_t *yellow,
                                     uint8_t bw_fill, uint8_t red_fill,
                                     uint8_t yellow_fill)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(panel_write_bwry_2bpp_cmd(0x10, bw, red, yellow,
                              bw_fill, red_fill, yellow_fill));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t panel_write_ssd2677_2bpp(const uint8_t *bw, const uint8_t *red,
                                     const uint8_t *yellow,
                                     uint8_t bw_fill, uint8_t red_fill,
                                     uint8_t yellow_fill)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(panel_write_bwry_2bpp_cmd(0x10, bw, red, yellow,
                              bw_fill, red_fill, yellow_fill));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static uint8_t e6_37_pack4(uint8_t bw, uint8_t red, uint8_t yellow,
                           uint8_t blue, uint8_t green,
                           int start_bit, const uint8_t color_map[16])
{
    uint8_t out = 0;
    for (int i = 0; i < 4; i++) {
        uint8_t src = e6_37_pixel_code(bw, red, yellow, blue, green,
                                       start_bit + i);
        uint8_t px = color_map[src & 0x0F] & 0x03;
        out = (uint8_t)((out << 2) | px);
    }
    return out;
}


static esp_err_t panel_write_e6_37_6c(const uint8_t *bw, const uint8_t *red,
                                 const uint8_t *yellow,
                                 const uint8_t *blue,
                                 const uint8_t *green,
                                 uint8_t bw_fill, uint8_t red_fill,
                                 uint8_t yellow_fill,
                                 uint8_t blue_fill,
                                 uint8_t green_fill)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start_us = esp_timer_get_time();
    ESP_LOGI(TAG, "E6 3.7: framebuffer display begin");
    EPD_TRY(e6_37_set_temperature_waveform(32));
    EPD_TRY(e6_37_write_pass_from_planes(bw, red, yellow, blue, green,
                                 bw_fill, red_fill, yellow_fill,
                                 blue_fill, green_fill,
                                 e6_37_color_map_pass1, "pass1"));
    EPD_TRY(e6_37_refresh_once("pass1"));

    EPD_TRY(e6_37_set_temperature_waveform(37));
    EPD_TRY(e6_37_write_pass_from_planes(bw, red, yellow, blue, green,
                                 bw_fill, red_fill, yellow_fill,
                                 blue_fill, green_fill,
                                 e6_37_color_map_pass2, "pass2"));
    EPD_TRY(e6_37_refresh_once("pass2"));
    EPD_TRY(e6_37_sleep());
    ESP_LOGI(TAG, "E6 3.7: framebuffer display done in %lld ms",
             (long long)((esp_timer_get_time() - start_us) / 1000LL));

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static inline uint8_t e6_gdeh037e01_pack_pair(uint8_t bw, uint8_t red,
                                       uint8_t yellow, uint8_t blue,
                                       uint8_t green, int bit)
{
    uint8_t first = e6_gdeh037e01_pixel_code(bw, red, yellow, blue, green, bit);
    uint8_t second = e6_gdeh037e01_pixel_code(bw, red, yellow, blue, green, bit + 1);
    return (uint8_t)((first << 4) | second);
}


static inline uint8_t e6_gdeh037e01_pack_pair_at(const uint8_t *bw,
                                          const uint8_t *red,
                                          const uint8_t *yellow,
                                          const uint8_t *blue,
                                          const uint8_t *green,
                                          int rb, int logical_x,
                                          int logical_y, uint8_t bw_fill,
                                          uint8_t red_fill, uint8_t yellow_fill,
                                          uint8_t blue_fill, uint8_t green_fill)
{
    uint8_t first = e6_gdeh037e01_pixel_code_at(
        bw, red, yellow, blue, green, rb, logical_x, logical_y,
        bw_fill, red_fill, yellow_fill, blue_fill, green_fill);
    uint8_t second = e6_gdeh037e01_pixel_code_at(
        bw, red, yellow, blue, green, rb, logical_x, logical_y + 1,
        bw_fill, red_fill, yellow_fill, blue_fill, green_fill);
    return (uint8_t)((first << 4) | second);
}


static uint8_t e6_gdeh037e01_pack_pair_reverse_at(const uint8_t *bw,
                                                  const uint8_t *red,
                                                  const uint8_t *yellow,
                                                  const uint8_t *blue,
                                                  const uint8_t *green,
                                                  int rb, int logical_x,
                                                  int logical_y_last,
                                                  uint8_t bw_fill,
                                                  uint8_t red_fill,
                                                  uint8_t yellow_fill,
                                                  uint8_t blue_fill,
                                                  uint8_t green_fill)
{
    uint8_t first = e6_gdeh037e01_pixel_code_at(
        bw, red, yellow, blue, green, rb, logical_x, logical_y_last,
        bw_fill, red_fill, yellow_fill, blue_fill, green_fill);
    uint8_t second = e6_gdeh037e01_pixel_code_at(
        bw, red, yellow, blue, green, rb, logical_x, logical_y_last - 1,
        bw_fill, red_fill, yellow_fill, blue_fill, green_fill);
    return (uint8_t)((first << 4) | second);
}


static esp_err_t panel_write_e6_gdeh037e01_4bpp(const uint8_t *bw,
                                                const uint8_t *red,
                                                const uint8_t *yellow,
                                                const uint8_t *blue,
                                                const uint8_t *green,
                                                uint8_t bw_fill, uint8_t red_fill,
                                                uint8_t yellow_fill, uint8_t blue_fill,
                                                uint8_t green_fill)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    uint8_t *line = NULL;
    const int rb = d->w / 8;
    const int wire_rb = EPD_GDEH037E01_WIRE_WIDTH / 2;
    const int wire_h = EPD_GDEH037E01_WIRE_HEIGHT;
    const size_t line_bytes = (size_t)wire_rb;

    if (d->w != 480 || d->h != 720 || (d->w & 7) != 0 || rb <= 0)
        return epd_failure(ESP_ERR_INVALID_SIZE);

    line = heap_caps_malloc(line_bytes, MALLOC_CAP_DMA);
    if (!line) {
        ESP_LOGE(TAG, "GDEH037E01 line DMA malloc failed: %u", (unsigned)line_bytes);
        return epd_failure(ESP_ERR_NO_MEM);
    }

    ESP_LOGI(TAG, "GDEH037E01: 4bpp data write begin (logical=%dx%d, wire=%dx%d, transpose+source-reverse, %u bytes/row)",
             d->w, d->h, EPD_GDEH037E01_WIRE_WIDTH, wire_h,
             (unsigned)line_bytes);
    EPD_TRY(epd_cmd(0x10));
    for (int wire_y = 0; wire_y < wire_h; wire_y++) {
        /* IST7601 scans 480 gate rows, each carrying 720 source pixels.
         * The application keeps the panel in portrait logical coordinates,
         * so the driver transposes x/y and reverses the source direction only
         * at the wire boundary. */
        for (int wire_x = 0; wire_x < EPD_GDEH037E01_WIRE_WIDTH; wire_x += 2)
            line[(size_t)(wire_x / 2)] = e6_gdeh037e01_pack_pair_reverse_at(
                bw, red, yellow, blue, green, rb, wire_y,
                EPD_GDEH037E01_WIRE_WIDTH - 1 - wire_x,
                bw_fill, red_fill, yellow_fill, blue_fill, green_fill);
        EPD_TRY(epd_bulk(line, line_bytes));
    }

    free(line);
    line = NULL;
    EPD_TRY(e6_gdeh037e01_refresh_sequence());
    ESP_LOGI(TAG, "GDEH037E01: 4bpp display done");
    return ESP_OK;

epd_fail:
    free(line);
    return epd_failure(epd_err);
}


static uint8_t el073tf1_pixel(uint8_t bw, uint8_t red, uint8_t yellow,
                            uint8_t blue, uint8_t green, int bit)
{
    if (!plane_bit_set(bw, bit)) return 0x0;
    if (plane_bit_set(yellow, bit)) return 0x2;
    if (plane_bit_set(red, bit)) return 0x3;
    if (plane_bit_set(blue, bit)) return 0x5;
    if (plane_bit_set(green, bit)) return 0x6;
    return 0x1;
}


static esp_err_t panel_write_el073tf1(const uint8_t *bw, const uint8_t *red,
                                     const uint8_t *yellow, const uint8_t *blue,
                                     const uint8_t *green, uint8_t bw_fill,
                                     uint8_t red_fill)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;
    if (epd_width() != 800 || epd_height() != 480)
        return epd_failure(ESP_ERR_INVALID_SIZE);
    line = heap_caps_malloc(400, MALLOC_CAP_DMA);
    if (!line) return epd_failure(ESP_ERR_NO_MEM);
    EPD_TRY(epd_cmd(0x04));
    EPD_TRY(el073tf1_wait_ready("power-on", true, 5000));
    EPD_TRY(epd_cmd(0x10));
    for (int row = 0; row < 480; row++) {
        for (int x = 0; x < 100; x++) {
            size_t off = (size_t)row * 100u + (size_t)x;
            uint8_t b = plane_byte_or_fill(bw, off, bw_fill);
            uint8_t r = plane_byte_or_fill(red, off, red_fill);
            uint8_t y = plane_byte_or_fill(yellow, off, 0);
            uint8_t u = plane_byte_or_fill(blue, off, 0);
            uint8_t g = plane_byte_or_fill(green, off, 0);
            for (int bit = 0; bit < 8; bit += 2)
                line[x * 4 + bit / 2] = (uint8_t)(
                    (el073tf1_pixel(b, r, y, u, g, bit) << 4) |
                     el073tf1_pixel(b, r, y, u, g, bit + 1));
        }
        EPD_TRY(epd_bulk(line, 400));
    }
    free(line);
    ESP_LOGI(TAG, "%s: 800x480 row-major 4bpp frame sent (192000 bytes)", el073tf1_log_name());
    return ESP_OK;
epd_fail:
    free(line);
    return epd_failure(epd_err);
}


/* PhotoPainter reference: aaa5498d07f76fe4351225a64ff6254c78c4e2cb.
 * Write RAM before PON. Code 7 (CLEAN/unavailable) is never emitted. */
static uint8_t ac073tc1_pixel(const uint8_t *const planes[6], size_t offset,
                             uint8_t mask, uint8_t bw_fill, uint8_t red_fill)
{
    if (!(plane_byte_or_fill(planes[0], offset, bw_fill) & mask)) return 0;
    static const uint8_t wire[] = {0, 4, 5, 3, 2, 6};
    for (unsigned p = 1; p < 6; ++p)
        if (plane_byte_or_fill(planes[p], offset, p == 1 ? red_fill : 0) & mask)
            return wire[p];
    return 1;
}


static esp_err_t panel_write_ac057tc1(const uint8_t *bw, const uint8_t *red,
                                     const uint8_t *yellow, const uint8_t *blue,
                                     const uint8_t *green, const uint8_t *orange,
                                     uint8_t bw_fill, uint8_t red_fill)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;
    if (epd_width() != 600 || epd_height() != 448) return epd_failure(ESP_ERR_INVALID_SIZE);
    line = heap_caps_malloc(300, MALLOC_CAP_DMA);
    if (!line) return epd_failure(ESP_ERR_NO_MEM);
    const uint8_t *planes[] = {bw, red, yellow, blue, green, orange};
    uint32_t crc = 0;
    EPD_TRY(cmd4(0x61, 0x02, 0x58, 0x01, 0xC0));
    EPD_TRY(epd_cmd(0x10));
    for (int y = 0; y < 448; ++y) {
        for (int x = 0; x < 600; x += 2) {
            size_t offset = (size_t)y * 75 + x / 8;
            uint8_t mask = 0x80u >> (x & 7);
            line[x / 2] = (uint8_t)(
                (ac073tc1_pixel(planes, offset, mask, bw_fill, red_fill) << 4) |
                 ac073tc1_pixel(planes, offset, mask >> 1, bw_fill, red_fill));
        }
        EPD_TRY(epd_bulk(line, 300));
        crc = esp_rom_crc32_le(crc, line, 300);
    }
    ESP_LOGI(TAG, "AC057TC1 frame sent: 600x448 seven-color 4bpp bytes=134400 crc32=%08x (not read back)", (unsigned)crc);
epd_fail:
    free(line);
    return epd_failure(epd_err);
}


static esp_err_t panel_write_ac073tc1(const uint8_t *bw, const uint8_t *red,
                                      const uint8_t *yellow, const uint8_t *blue,
                                      const uint8_t *green, const uint8_t *orange,
                                      uint8_t bw_fill, uint8_t red_fill)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *line = NULL;
    if (!s_ac073_diag_active) ac073_diag_begin();
    if (epd_width() != 800 || epd_height() != 480) {
        epd_err = ESP_ERR_INVALID_SIZE;
        goto epd_fail;
    }
    line = heap_caps_malloc(400, MALLOC_CAP_DMA);
    if (!line) { epd_err = ESP_ERR_NO_MEM; goto epd_fail; }
    const uint8_t *planes[] = {bw, red, yellow, blue, green, orange};
    int64_t mark = esp_timer_get_time();
    epd_err = epd_cmd(0x10);
    s_ac073_diag.spi_us += (uint64_t)(esp_timer_get_time() - mark);
    if (epd_err != ESP_OK) goto epd_fail;
    for (int y = 0; y < 480; ++y) {
        uint32_t ink_pixels[7] = {0};
        mark = esp_timer_get_time();
        for (int x = 0; x < 800; x += 2) {
            size_t offset = (size_t)y * 100 + x / 8;
            uint8_t mask = 0x80u >> (x & 7);
            uint8_t left = ac073tc1_pixel(planes, offset, mask, bw_fill, red_fill);
            uint8_t right = ac073tc1_pixel(planes, offset, mask >> 1, bw_fill, red_fill);
            if (left > 6 || right > 6) {
                epd_err = ESP_ERR_INVALID_ARG;
                goto epd_fail;
            }
            line[x / 2] = (uint8_t)((left << 4) | right);
            ink_pixels[left]++;
            ink_pixels[right]++;
        }
        uint32_t crc = esp_rom_crc32_le(s_ac073_diag.frame_crc32, line, 400);
        s_ac073_diag.pack_us += (uint64_t)(esp_timer_get_time() - mark);
        mark = esp_timer_get_time();
        epd_err = epd_bulk(line, 400);
        s_ac073_diag.spi_us += (uint64_t)(esp_timer_get_time() - mark);
        if (epd_err != ESP_OK) goto epd_fail;
        /* A failed SPI transaction may have sent a partial row: do not count it. */
        s_ac073_diag.frame_crc32 = crc;
        s_ac073_diag.frame_bytes += 400;
        for (unsigned i = 0; i < 7; ++i) s_ac073_diag.ink_pixels[i] += ink_pixels[i];
    }
    s_ac073_diag.frame_complete = s_ac073_diag.frame_bytes == 192000;
    ESP_LOGI(TAG, "AC073TC1: 800x480 seven-color 4bpp frame sent (192000 bytes)");
epd_fail:
    free(line);
    if (epd_err != ESP_OK) ac073_diag_finish(epd_err);
    return epd_failure(epd_err);
}


/* One protocol recipe, with borrowed memory, a sequential file, or constant
 * planes. Keep the existing bounded DMA writers and their error behavior;
 * this adapter never allocates or copies a complete framebuffer. */
typedef struct {
    FILE *file;
    const uint8_t *bw, *red;
    uint8_t bw_fill, red_fill;
    bool fill, has_red_file;
} epd_plane_source_t;

typedef enum { SOURCE_BW, SOURCE_RED, SOURCE_WHITE } epd_source_plane_t;

static esp_err_t source_write_plane(const epd_plane_source_t *source, uint8_t cmd,
                                    epd_source_plane_t plane, bool invert,
                                    bool rewind, int pb)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t blank = plane == SOURCE_RED && !invert ? 0x00 : 0xFF;
    if (source->file) {
        EPD_TRY(epd_cmd(cmd));
        if (rewind && fseek(source->file, 0, SEEK_SET) != 0)
            return epd_failure(ESP_FAIL);
        if (plane == SOURCE_WHITE || (plane == SOURCE_RED && !source->has_red_file))
            return epd_failure(epd_fill(blank, (size_t)pb));
        return file_send_plane(source->file, pb, invert);
    }
    if (source->fill && plane != SOURCE_WHITE) {
        uint8_t value = plane == SOURCE_BW ? source->bw_fill : source->red_fill;
        return panel_write_plane(cmd, NULL, invert ? (uint8_t)~value : value, false, pb);
    }
    const uint8_t *bytes = plane == SOURCE_BW ? source->bw :
                           plane == SOURCE_RED ? source->red : NULL;
    return panel_write_plane(cmd, bytes, blank, invert, pb);
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t panel_write_standard_planes(const epd_plane_source_t *source, int pb)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    switch (d->data_mode) {
    case EPD_CMD_DATA_24_26:
        EPD_TRY(source_write_plane(source, 0x24, SOURCE_BW,
                                  panel_needs_inverted_black_plane(), false, pb));
        if (panel_is_ws426_bw()) {
            EPD_TRY(d->cursor_home());
            EPD_TRY(source_write_plane(source, 0x26, SOURCE_BW, false, true, pb));
        }
        if (d->has_red) {
            if (d->cursor_home) EPD_TRY(d->cursor_home());
            EPD_TRY(source_write_plane(source, 0x26, SOURCE_RED, false, false, pb));
        }
        break;
    case EPD_CMD_DATA_24_26_SSD16XX:
        EPD_TRY(source_write_plane(source, 0x24, SOURCE_BW,
                                  panel_uses_inverted_ssd16xx_black_plane(), false, pb));
        if (d->cursor_home) EPD_TRY(d->cursor_home());
        EPD_TRY(source_write_plane(source, 0x26, d->has_red ? SOURCE_RED : SOURCE_WHITE,
                                  d->has_red && !panel_uses_noninverted_ssd16xx_red_plane(),
                                  !d->has_red, pb));
        break;
    case EPD_CMD_DATA_10_13:
        EPD_TRY(source_write_plane(source, 0x10, SOURCE_BW, false, false, pb));
        EPD_TRY(source_write_plane(source, 0x13, d->has_red ? SOURCE_RED : SOURCE_BW,
                                  false, !d->has_red, pb));
        break;
    default:
        return epd_failure(ESP_ERR_NOT_SUPPORTED);
    }
    return ESP_OK;
epd_fail:
    return epd_failure(epd_err);
}

static esp_err_t panel_write_bw_red_data(const uint8_t *bw, const uint8_t *red, int pb)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    if (panel_is_ws426_bw()) EPD_TRY(ws426_prepare_full());
    if (d->cursor_home)
        EPD_TRY(d->cursor_home());

    const epd_plane_source_t source = { .bw = bw, .red = red };

    switch (d->data_mode) {
    case EPD_CMD_DATA_MIAOYUE_SSD1677:
        EPD_TRY(miaoyue_ssd1677_write_image(bw, 0xFF));
        break;
    case EPD_CMD_DATA_EL057TD1_4BPP:
        EPD_TRY(el057td1_write_image(bw, 0xFF));
        break;
    case EPD_CMD_DATA_24_26:
        if (panel_uses_hink_ssd1619_wire_format()) {
            if (d->has_red) {
                EPD_TRY(hink_ssd1619_write_plane(0x26, red, 0x00, false, pb));
                if (d->cursor_home)
                    EPD_TRY(d->cursor_home());
            }
            EPD_TRY(hink_ssd1619_write_plane(0x24, bw, 0xFF, true, pb));
            break;
        }
        EPD_TRY(panel_write_standard_planes(&source, pb));
        break;
    case EPD_CMD_DATA_24_26_SSD16XX:
    case EPD_CMD_DATA_10_13:
        EPD_TRY(panel_write_standard_planes(&source, pb));
        break;
    case EPD_CMD_DATA_10_92_13:
    case EPD_CMD_DATA_UC81XX_REF:
        EPD_TRY(epd_cmd(0x91));
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(panel_write_plane(0x10, d->has_red ? bw : NULL, 0xFF, false, pb));
        EPD_TRY(epd_cmd(0x92));
        EPD_TRY(epd_cmd(0x91));
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(panel_write_plane(0x13, d->has_red ? red : bw, d->has_red ? 0xFF : 0xFF, d->has_red, pb));
        EPD_TRY(epd_cmd(0x92));
        break;
    case EPD_CMD_DATA_UC8179_75_BWR:
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(panel_write_plane(0x10, bw, 0xFF, false, pb));
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(panel_write_plane(0x13, red, 0xFF, true, pb));
        break;
    case EPD_CMD_DATA_10_13_INV_RED:
        EPD_TRY(panel_write_plane(0x10, bw, 0xFF, false, pb));
        EPD_TRY(panel_write_plane(0x13, red, 0xFF, true, pb));
        break;
    case EPD_CMD_DATA_10_13_DUMMY:
        EPD_TRY(epd_dat(0x00));
        EPD_TRY(panel_write_plane(0x10, bw, 0xFF, false, pb));
        EPD_TRY(panel_write_plane(0x13, d->has_red ? red : NULL, d->has_red ? 0x00 : 0xFF, false, pb));
        break;
    case EPD_CMD_DATA_10_13_INV_BLACK_DUMMY:
        EPD_TRY(epd_dat(0x00));
        EPD_TRY(panel_write_plane(0x10, bw, 0xFF, true, pb));
        EPD_TRY(panel_write_plane(0x13, red, 0x00, false, pb));
        break;
    case EPD_CMD_DATA_DUAL_SSD:
        EPD_TRY(panel_write_dualssd_data(bw, red, 0xFF, 0x00));
        break;
    case EPD_CMD_DATA_UC8159_INTERLEAVED:
        EPD_TRY(panel_write_uc8159_interleaved(bw, d->has_red ? red : NULL, 0xFF, 0x00));
        break;
    case EPD_CMD_DATA_JD796XX_2BPP:
        EPD_TRY(panel_write_jd796xx_2bpp(bw, red, NULL, 0xFF, 0x00, 0x00));
        break;
    case EPD_CMD_DATA_SSD2677_2BPP:
        EPD_TRY(panel_write_ssd2677_2bpp(bw, red, NULL, 0xFF, 0x00, 0x00));
        break;
    case EPD_CMD_DATA_E6_3IN7_6C:
        EPD_TRY(panel_write_e6_37_6c(bw, red, NULL, NULL, NULL,
                             0xFF, 0x00, 0x00, 0x00, 0x00));
        break;
    case EPD_CMD_DATA_E6_GDEH037E01_4BPP:
        EPD_TRY(panel_write_e6_gdeh037e01_4bpp(bw, red, NULL, NULL, NULL,
                                               0xFF, 0x00, 0x00, 0x00, 0x00));
        break;
    case EPD_CMD_DATA_EL073TF1_4BPP:
        EPD_TRY(panel_write_el073tf1(bw, red, NULL, NULL, NULL, 0xFF, 0x00));
        break;
    case EPD_CMD_DATA_AC073TC1_4BPP:
        EPD_TRY(panel_write_ac073tc1(bw, red, NULL, NULL, NULL, NULL, 0xFF, 0x00));
        break;
    case EPD_CMD_DATA_AC057TC1_4BPP:
        EPD_TRY(panel_write_ac057tc1(bw, red, NULL, NULL, NULL, NULL, 0xFF, 0));
        break;
    case EPD_CMD_DATA_UC8253_BW:
        EPD_TRY(panel_write_plane(0x10,
                          previous_bw_matches_current_panel() ? s_previous_bw : NULL,
                          0xFF, false, pb));
        EPD_TRY(panel_write_plane(0x13, bw, 0xFF, false, pb));
        break;
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t panel_write_bw_red(const uint8_t *bw, const uint8_t *red, int pb)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(panel_ensure_ready());
    EPD_TRY(panel_write_bw_red_data(bw, red, pb));
    EPD_TRY(panel_desc()->refresh());
    if (panel_is_uc8253_37()) {
        if (previous_bw_store(bw, pb))
            s_uc8253_partial_refresh_count = 0;
        else
            previous_bw_invalidate();
    }
    if (panel_is_uc8179_75_bwr()) {
        if (previous_bw_store(bw, pb)) {
            s_uc8179_red_signature = plane_signature(red, pb, 0x00);
            s_uc8179_red_signature_valid = true;
            s_uc8179_partial_refresh_count = 0;
        } else {
            previous_bw_invalidate();
        }
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t file_send_plane(FILE *f, int pb, bool invert)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *buf = NULL;

    buf = heap_caps_malloc(EPD_FILL_CHUNK, MALLOC_CAP_DMA);
    if (!buf) {
        ESP_LOGE(TAG, "file plane DMA malloc failed");
        return epd_failure(ESP_ERR_NO_MEM);
    }

    EPD_TRY(gpio_set_level(PIN_EPD_DC, 1));
    size_t sent = 0;
    esp_err_t ret = ESP_OK;
    while (sent < (size_t)pb) {
        size_t n = ((size_t)pb - sent > EPD_FILL_CHUNK) ? EPD_FILL_CHUNK : ((size_t)pb - sent);
        size_t got = fread(buf, 1, n, f);
        if (got != n) {
            ESP_LOGE(TAG, "file plane short: %u / %u", (unsigned)got, (unsigned)n);
            ret = ESP_ERR_INVALID_SIZE;
            break;
        }
        if (invert) {
            for (size_t i = 0; i < n; i++)
                buf[i] = (uint8_t)~buf[i];
        }
        EPD_TRY(ret = spi_tx(buf, n));
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "file plane spi err %s", esp_err_to_name(ret));
            break;
        }
        sent += n;
    }

    free(buf);
    buf = NULL;
    return epd_failure(ret);

epd_fail:
    free(buf);
    return epd_failure(epd_err);
}


static esp_err_t file_read_row(FILE *f, long base, int row, int rb,
                               uint8_t *dst, uint8_t fill)
{
    if (base < 0) {
        memset(dst, fill, (size_t)rb);
        return ESP_OK;
    }
    if (fseek(f, base + (long)row * rb, SEEK_SET) != 0)
        return ESP_FAIL;
    if (fread(dst, 1, (size_t)rb, f) != (size_t)rb)
        return ESP_ERR_INVALID_SIZE;
    return ESP_OK;
}


static esp_err_t file_read_plane(FILE *f, long base, size_t bytes,
                                 uint8_t *dst, uint8_t fill)
{
    if (base < 0) {
        memset(dst, fill, bytes);
        return ESP_OK;
    }
    if (fseek(f, base, SEEK_SET) != 0)
        return ESP_FAIL;
    if (fread(dst, 1, bytes, f) != bytes)
        return ESP_ERR_INVALID_SIZE;
    return ESP_OK;
}


static esp_err_t file_send_el073tf1(FILE *f, int pb, bool red, bool yellow,
                                   bool blue, bool green)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *planes = NULL;
    if (!f || pb != 48000)
        return epd_failure(ESP_ERR_INVALID_SIZE);
    /* Read each plane once, before powering on. No per-row SPIFFS seeks. */
    planes = heap_caps_malloc((size_t)pb * 5u, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!planes)
        planes = heap_caps_malloc((size_t)pb * 5u, MALLOC_CAP_8BIT);
    if (!planes) return epd_failure(ESP_ERR_NO_MEM);
    const bool present[] = {true, red, yellow, blue, green};
    for (int i = 0; i < 5; i++)
        EPD_TRY(file_read_plane(f, present[i] ? (long)pb * i : -1,
                               (size_t)pb, planes + (size_t)pb * i, i ? 0 : 0xFF));
    EPD_TRY(panel_write_el073tf1(planes, planes + pb, planes + pb * 2,
                               planes + pb * 3, planes + pb * 4, 0xFF, 0));
epd_fail:
    free(planes);
    return epd_failure(epd_err);
}


static esp_err_t file_send_acep7(FILE *f, int pb)
{
    esp_err_t epd_err = ESP_OK;
    const int expected_pb = s_panel == EPD_PANEL_AC057TC1_7C ? 33600 : 48000;
    if (!f || pb != expected_pb || fseek(f, 0, SEEK_END)) return ESP_ERR_INVALID_SIZE;
    long size = ftell(f);
    if (size < pb || size > (long)pb * 6 || size % pb) return ESP_ERR_INVALID_SIZE;
    uint8_t *planes = heap_caps_malloc((size_t)pb * 6, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!planes) planes = heap_caps_malloc((size_t)pb * 6, MALLOC_CAP_8BIT);
    if (!planes) return ESP_ERR_NO_MEM;
    for (int p = 0; p < 6; ++p)
        EPD_TRY(file_read_plane(f, p < size / pb ? (long)pb * p : -1,
                               pb, planes + (size_t)pb * p, p == 0 ? 0xFF : 0));
    if (s_panel == EPD_PANEL_AC057TC1_7C)
        EPD_TRY(panel_write_ac057tc1(planes, planes+pb, planes+pb*2, planes+pb*3,
                                   planes+pb*4, planes+pb*5, 0xFF, 0));
    else
        EPD_TRY(panel_write_ac073tc1(planes, planes+pb, planes+pb*2, planes+pb*3,
                                   planes+pb*4, planes+pb*5, 0xFF, 0));
epd_fail:
    free(planes);
    return epd_failure(epd_err);
}


static esp_err_t file_send_e6_gdeh037e01(FILE *f, int pb,
                                         bool has_red_file,
                                         bool has_yellow_file,
                                         bool has_blue_file,
                                         bool has_green_file)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *bw = NULL;
    uint8_t *red = NULL;
    uint8_t *yellow = NULL;
    uint8_t *blue = NULL;
    uint8_t *green = NULL;
    uint8_t *out = NULL;
    const epd_panel_desc_t *d = panel_desc();
    const int rb = d->w / 8;
    const int wire_rb = EPD_GDEH037E01_WIRE_WIDTH / 2;
    const size_t out_bytes = (size_t)wire_rb;

    if (!f || d->w != 480 || d->h != 720 || pb != rb * d->h)
        return epd_failure(ESP_ERR_INVALID_SIZE);

    bw = heap_caps_malloc((size_t)pb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    red = heap_caps_malloc((size_t)pb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    yellow = heap_caps_malloc((size_t)pb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    blue = heap_caps_malloc((size_t)pb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    green = heap_caps_malloc((size_t)pb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    out = heap_caps_malloc(out_bytes, MALLOC_CAP_DMA);
    if (!bw || !red || !yellow || !blue || !green || !out) {
        free(bw);
        free(red);
        free(yellow);
        free(blue);
        free(green);
        free(out);
        return epd_failure(ESP_ERR_NO_MEM);
    }

    const long red_base = has_red_file ? (long)pb : -1;
    const long yellow_base = has_yellow_file ? (long)pb * 2L : -1;
    const long blue_base = has_blue_file ? (long)pb * 3L : -1;
    const long green_base = has_green_file ? (long)pb * 4L : -1;
    EPD_TRY(file_read_plane(f, 0, (size_t)pb, bw, 0xFF));
    EPD_TRY(file_read_plane(f, red_base, (size_t)pb, red, 0x00));
    EPD_TRY(file_read_plane(f, yellow_base, (size_t)pb, yellow, 0x00));
    EPD_TRY(file_read_plane(f, blue_base, (size_t)pb, blue, 0x00));
    EPD_TRY(file_read_plane(f, green_base, (size_t)pb, green, 0x00));

    ESP_LOGI(TAG, "GDEH037E01: file data write begin (logical=%dx%d, wire=%dx%d, transpose+source-reverse, %u bytes/row)",
             d->w, d->h, EPD_GDEH037E01_WIRE_WIDTH,
             EPD_GDEH037E01_WIRE_HEIGHT, (unsigned)out_bytes);
    EPD_TRY(epd_cmd(0x10));
    for (int wire_y = 0; wire_y < EPD_GDEH037E01_WIRE_HEIGHT; wire_y++) {
        for (int wire_x = 0; wire_x < EPD_GDEH037E01_WIRE_WIDTH; wire_x += 2)
            out[(size_t)(wire_x / 2)] = e6_gdeh037e01_pack_pair_reverse_at(
                bw, red, yellow, blue, green, rb, wire_y,
                EPD_GDEH037E01_WIRE_WIDTH - 1 - wire_x,
                0xFF, 0x00, 0x00, 0x00, 0x00);
        EPD_TRY(epd_bulk(out, out_bytes));
    }

    free(bw);
    free(red);
    free(yellow);
    free(blue);
    free(green);
    free(out);
    return e6_gdeh037e01_refresh_sequence();

epd_fail:
    free(bw);
    free(red);
    free(yellow);
    free(blue);
    free(green);
    free(out);
    return epd_failure(epd_err);
}


static esp_err_t file_send_dualssd_plane(FILE *f, long base, int rb, int H,
                                         uint8_t fill, uint8_t cmd,
                                         bool right_half)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *row = NULL;
    uint8_t *out = NULL;

    int len = rb / 2 + 1;
    int start = right_half ? rb / 2 : 0;
    row = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    out = heap_caps_malloc((size_t)len, MALLOC_CAP_DMA);
    if (!row || !out) {
        free(row);
        row = NULL;
        free(out);
        out = NULL;
        return epd_failure(ESP_ERR_NO_MEM);
    }

    EPD_TRY(epd_cmd(cmd));
    esp_err_t ret = ESP_OK;
    for (int y = 0; y < H; y++) {
        EPD_TRY(ret = file_read_row(f, base, y, rb, row, fill));
        if (ret != ESP_OK)
            break;
        memcpy(out, row + start, (size_t)len);
        EPD_TRY(epd_bulk(out, (size_t)len));
    }

    free(row);
    row = NULL;
    free(out);
    out = NULL;
    return epd_failure(ret);

epd_fail:
    free(row);
    free(out);
    return epd_failure(epd_err);
}


static esp_err_t file_send_dualssd(FILE *f, int pb, bool has_red_file)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    int rb = d->w / 8;
    long red_base = has_red_file ? (long)pb : -1;
    esp_err_t ret;
    EPD_TRY(ret = file_send_dualssd_plane(f, 0, rb, d->h, 0xFF, 0x24, true));
    if (ret == ESP_OK && d->has_red)
        EPD_TRY(ret = file_send_dualssd_plane(f, red_base, rb, d->h, 0x00, 0x26, true));
    if (ret == ESP_OK)
        EPD_TRY(ret = file_send_dualssd_plane(f, 0, rb, d->h, 0xFF, 0xA4, false));
    if (ret == ESP_OK && d->has_red)
        EPD_TRY(ret = file_send_dualssd_plane(f, red_base, rb, d->h, 0x00, 0xA6, false));
    return epd_failure(ret);

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t file_send_uc8159_interleaved(FILE *f, int pb, bool has_red_file)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *bw = NULL;
    uint8_t *red = NULL;
    uint8_t *out = NULL;

    int rb = epd_width() / 8;
    int H = epd_height();
    bw = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    red = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    out = heap_caps_malloc((size_t)rb * 4u, MALLOC_CAP_DMA);
    if (!bw || !red || !out) {
        free(bw);
        bw = NULL;
        free(red);
        red = NULL;
        free(out);
        out = NULL;
        return epd_failure(ESP_ERR_NO_MEM);
    }

    const bool use_red = panel_desc()->has_red && has_red_file;
    long red_base = use_red ? (long)pb : -1;
    if (s_panel == EPD_PANEL_ED057TC1_BWY) {
        if (fseek(f, 0, SEEK_END)) { epd_err = ESP_FAIL; goto epd_fail; }
        long size = ftell(f);
        if (size < pb || size > (long)pb * 3 || size % pb) {
            epd_err = ESP_ERR_INVALID_SIZE; goto epd_fail;
        }
        /* BWY raw: black/yellow; also accept black/red-placeholder/yellow. */
        red_base = size >= (long)pb * 3 ? (long)pb * 2 : size >= (long)pb * 2 ? pb : -1;
    }
    EPD_TRY(epd_cmd(0x10));
    esp_err_t ret = ESP_OK;
    for (int y = 0; y < H; y++) {
        EPD_TRY(ret = file_read_row(f, 0, y, rb, bw, 0xFF));
        if (ret != ESP_OK)
            break;
        EPD_TRY(ret = file_read_row(f, red_base, y, rb, red, 0x00));
        if (ret != ESP_OK)
            break;
        for (int x = 0; x < rb; x++)
            uc8159_interleave_color(out + (size_t)x * 4u, bw[x], red[x]);
        EPD_TRY(epd_bulk(out, (size_t)rb * 4u));
    }
    EPD_TRY(uc8159_data_stop());

    free(bw);
    bw = NULL;
    free(red);
    red = NULL;
    free(out);
    out = NULL;
    return epd_failure(ret);

epd_fail:
    free(bw);
    free(red);
    free(out);
    return epd_failure(epd_err);
}


static esp_err_t file_send_bwry_2bpp_cmd(FILE *f, int pb, bool has_red_file,
                                         bool has_yellow_file,
                                         uint8_t data_cmd)
{
    esp_err_t epd_err = ESP_OK;
    uint8_t *bw = NULL;
    uint8_t *red = NULL;
    uint8_t *yellow = NULL;
    uint8_t *out = NULL;

    int rb = epd_width() / 8;
    bool a0 = s_panel == EPD_PANEL_HUAWEI_398_A0_BWRY;
    int H = a0 ? 600 : epd_height();
    bw = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    red = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    yellow = heap_caps_malloc((size_t)rb, MALLOC_CAP_8BIT);
    out = heap_caps_malloc((size_t)rb * 2u, MALLOC_CAP_DMA);
    if (!bw || !red || !yellow || !out) {
        free(bw);
        bw = NULL;
        free(red);
        red = NULL;
        free(yellow);
        yellow = NULL;
        free(out);
        out = NULL;
        return epd_failure(ESP_ERR_NO_MEM);
    }

    long red_base = has_red_file ? (long)pb : -1;
    long yellow_base = has_yellow_file ? (long)pb * 2L : -1;
    EPD_TRY(epd_cmd(data_cmd));
    esp_err_t ret = ESP_OK;
    for (int y = 0; y < H; y++) {
        int source_y = a0 ? huawei_398_a0_source_row(y) : y;
        if (source_y < 0) {
            memset(out, 0x55, (size_t)rb * 2u);
            EPD_TRY(epd_bulk(out, (size_t)rb * 2u));
            continue;
        }
        EPD_TRY(ret = file_read_row(f, 0, source_y, rb, bw, 0xFF));
        if (ret != ESP_OK)
            break;
        EPD_TRY(ret = file_read_row(f, red_base, source_y, rb, red, 0x00));
        if (ret != ESP_OK)
            break;
        EPD_TRY(ret = file_read_row(f, yellow_base, source_y, rb, yellow, 0x00));
        if (ret != ESP_OK)
            break;
        for (int x = 0; x < rb; x++) {
            out[(size_t)x * 2u] = jd796xx_pack4(bw[x], red[x], yellow[x], 0);
            out[(size_t)x * 2u + 1u] = jd796xx_pack4(bw[x], red[x], yellow[x], 4);
        }
        if (a0)
            huawei_398_a0_mirror_row(out, (size_t)rb * 2u);
        EPD_TRY(epd_bulk(out, (size_t)rb * 2u));
    }
    if (a0 && ret == ESP_OK)
        ESP_LOGW(TAG, "A0 mapped file v2 0x%02X sent: 2x276 image + 2x24 padding rows = %d bytes mirror-x=1",
                 data_cmd, H * rb * 2);

    free(bw);
    bw = NULL;
    free(red);
    red = NULL;
    free(yellow);
    yellow = NULL;
    free(out);
    out = NULL;
    return epd_failure(ret);

epd_fail:
    free(bw);
    free(red);
    free(yellow);
    free(out);
    return epd_failure(epd_err);
}


static esp_err_t file_send_jd796xx_2bpp(FILE *f, int pb, bool has_red_file,
                                        bool has_yellow_file)
{
    esp_err_t epd_err = ESP_OK;
    if (!f || pb <= 0 || pb != epd_plane_bytes())
        return epd_failure(ESP_ERR_INVALID_SIZE);

    /* SPIFFS plane-to-plane seeks per row dominate large image display time. */
    uint8_t *planes = heap_caps_malloc((size_t)pb * 3u,
                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!planes) {
        ESP_LOGI(TAG, "BWRY file: PSRAM preload unavailable, using row stream");
        return file_send_bwry_2bpp_cmd(f, pb, has_red_file, has_yellow_file, 0x10);
    }

    int64_t start_us = esp_timer_get_time();
    EPD_TRY(file_read_plane(f, 0, (size_t)pb, planes, 0xFF));
    EPD_TRY(file_read_plane(f, has_red_file ? (long)pb : -1,
                            (size_t)pb, planes + pb, 0x00));
    EPD_TRY(file_read_plane(f, has_yellow_file ? (long)pb * 2L : -1,
                            (size_t)pb, planes + 2 * pb, 0x00));
    ESP_LOGI(TAG, "BWRY file preload: %d bytes in %lld ms, display from PSRAM",
             pb * (1 + has_red_file + has_yellow_file),
             (long long)((esp_timer_get_time() - start_us) / 1000LL));
    EPD_TRY(panel_write_bwry_2bpp_cmd(0x10, planes, planes + pb, planes + 2 * pb,
                                     0xFF, 0x00, 0x00));
    free(planes);
    return ESP_OK;

epd_fail:
    free(planes);
    return epd_failure(epd_err);
}


static esp_err_t file_send_ssd2677_2bpp(FILE *f, int pb, bool has_red_file,
                                        bool has_yellow_file)
{
    esp_err_t epd_err = ESP_OK;
    { EPD_TRY(file_send_bwry_2bpp_cmd(f, pb, has_red_file, has_yellow_file, 0x10)); return ESP_OK; };

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t file_send_e6_37_6c(FILE *f, int pb, bool has_red_file,
                                    bool has_yellow_file,
                                    bool has_blue_file,
                                    bool has_green_file)
{
    esp_err_t epd_err = ESP_OK;
    int64_t start_us = esp_timer_get_time();
    ESP_LOGI(TAG, "E6 3.7: file display begin (pb=%d)", pb);
    EPD_TRY(e6_37_set_temperature_waveform(32));
    esp_err_t ret;
    EPD_TRY(ret = e6_37_write_pass_from_file(f, pb, has_red_file, has_yellow_file,
                                               has_blue_file, has_green_file,
                                               e6_37_color_map_pass1, "pass1"));
    if (ret != ESP_OK)
        return epd_failure(ret);
    EPD_TRY(e6_37_refresh_once("pass1"));

    EPD_TRY(e6_37_set_temperature_waveform(37));
    EPD_TRY(ret = e6_37_write_pass_from_file(f, pb, has_red_file, has_yellow_file,
                                     has_blue_file, has_green_file,
                                     e6_37_color_map_pass2, "pass2"));
    if (ret != ESP_OK)
        return epd_failure(ret);
    EPD_TRY(e6_37_refresh_once("pass2"));
    EPD_TRY(e6_37_sleep());
    ESP_LOGI(TAG, "E6 3.7: file display done in %lld ms",
             (long long)((esp_timer_get_time() - start_us) / 1000LL));
    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t file_send_miaoyue_ssd1677(FILE *f, int pb)
{
    if (!f || pb != 48000)
        return epd_failure(ESP_ERR_INVALID_SIZE);
    /* Reverse rows and reseed both controller RAMs from one bounded target
     * allocation, rather than repeated SPIFFS seeks or a host previous frame. */
    uint8_t *bw = heap_caps_malloc((size_t)pb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bw) bw = heap_caps_malloc((size_t)pb, MALLOC_CAP_8BIT);
    if (!bw) return epd_failure(ESP_ERR_NO_MEM);
    esp_err_t err = file_read_plane(f, 0, (size_t)pb, bw, 0xFF);
    if (err == ESP_OK) err = miaoyue_ssd1677_write_image(bw, 0xFF);
    free(bw);
    return epd_failure(err);
}

static esp_err_t file_send_el057td1(FILE *f, int pb)
{
    if (!f || pb != 33600)
        return epd_failure(ESP_ERR_INVALID_SIZE);
    uint8_t *bw = heap_caps_malloc((size_t)pb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bw)
        bw = heap_caps_malloc((size_t)pb, MALLOC_CAP_8BIT);
    if (!bw)
        return epd_failure(ESP_ERR_NO_MEM);
    /* Read the complete target before starting either cleaning pass. */
    esp_err_t err = file_read_plane(f, 0, (size_t)pb, bw, 0xFF);
    if (err == ESP_OK)
        err = el057td1_write_image(bw, 0xFF);
    free(bw);
    return epd_failure(err);
}

static esp_err_t panel_write_bw_red_file(FILE *f, int pb, bool has_red_file,
                                         bool has_yellow_file,
                                         bool has_blue_file,
                                         bool has_green_file)
{
    esp_err_t epd_err = ESP_OK;
    const epd_panel_desc_t *d = panel_desc();
    esp_err_t ret = ESP_OK;
    if (panel_is_ws426_bw()) EPD_TRY(ws426_prepare_full());
    if (d->cursor_home)
        EPD_TRY(d->cursor_home());

    const epd_plane_source_t source = { .file = f, .has_red_file = has_red_file };

    switch (d->data_mode) {
    case EPD_CMD_DATA_MIAOYUE_SSD1677:
        EPD_TRY(ret = file_send_miaoyue_ssd1677(f, pb));
        break;
    case EPD_CMD_DATA_EL057TD1_4BPP:
        EPD_TRY(ret = file_send_el057td1(f, pb));
        break;
    case EPD_CMD_DATA_24_26:
        if (panel_uses_hink_ssd1619_wire_format()) {
            if (has_red_file && fseek(f, (long)pb, SEEK_SET) != 0)
                return epd_failure(ESP_FAIL);
            EPD_TRY(ret = hink_ssd1619_file_plane(0x26, f, pb, has_red_file, false, 0x00));
            if (ret != ESP_OK)
                return epd_failure(ret);
            if (fseek(f, 0, SEEK_SET) != 0)
                return epd_failure(ESP_FAIL);
            if (d->cursor_home)
                EPD_TRY(d->cursor_home());
            EPD_TRY(ret = hink_ssd1619_file_plane(0x24, f, pb, true, true, 0xFF));
        } else {
            EPD_TRY(ret = panel_write_standard_planes(&source, pb));
        }
        break;
    case EPD_CMD_DATA_24_26_SSD16XX:
    case EPD_CMD_DATA_10_13:
        EPD_TRY(panel_write_standard_planes(&source, pb));
        break;
    case EPD_CMD_DATA_10_92_13:
    case EPD_CMD_DATA_UC81XX_REF:
        EPD_TRY(epd_cmd(0x91));
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(epd_cmd(0x10));
        if (d->has_red) {
            EPD_TRY(ret = file_send_plane(f, pb, false));
            if (ret != ESP_OK)
                return epd_failure(ret);
        } else {
            EPD_TRY(epd_fill(0xFF, (size_t)pb));
        }
        EPD_TRY(epd_cmd(0x92));
        EPD_TRY(epd_cmd(0x91));
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(epd_cmd(0x13));
        if (d->has_red) {
            EPD_TRY(ret = has_red_file ? file_send_plane(f, pb, true) : epd_fill(0xFF, (size_t)pb));
        } else {
            if (fseek(f, 0, SEEK_SET) != 0)
                return epd_failure(ESP_FAIL);
            EPD_TRY(ret = file_send_plane(f, pb, false));
        }
        EPD_TRY(epd_cmd(0x92));
        break;
    case EPD_CMD_DATA_UC8179_75_BWR:
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(epd_cmd(0x10));
        EPD_TRY(ret = file_send_plane(f, pb, false));
        if (ret != ESP_OK)
            return epd_failure(ret);
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(epd_cmd(0x13));
        EPD_TRY(ret = has_red_file ? file_send_plane(f, pb, true) : epd_fill(0xFF, (size_t)pb));
        break;
    case EPD_CMD_DATA_10_13_INV_RED:
        EPD_TRY(epd_cmd(0x10));
        EPD_TRY(ret = file_send_plane(f, pb, false));
        if (ret != ESP_OK)
            return epd_failure(ret);
        EPD_TRY(epd_cmd(0x13));
        EPD_TRY(ret = has_red_file ? file_send_plane(f, pb, true) : epd_fill(0xFF, (size_t)pb));
        break;
    case EPD_CMD_DATA_10_13_DUMMY:
        EPD_TRY(epd_dat(0x00));
        EPD_TRY(epd_cmd(0x10));
        EPD_TRY(ret = file_send_plane(f, pb, false));
        if (ret != ESP_OK)
            return epd_failure(ret);
        EPD_TRY(epd_cmd(0x13));
        EPD_TRY(ret = has_red_file ? file_send_plane(f, pb, false) : epd_fill(d->has_red ? 0x00 : 0xFF, (size_t)pb));
        break;
    case EPD_CMD_DATA_10_13_INV_BLACK_DUMMY:
        EPD_TRY(epd_dat(0x00));
        EPD_TRY(epd_cmd(0x10));
        EPD_TRY(ret = file_send_plane(f, pb, true));
        if (ret != ESP_OK)
            return epd_failure(ret);
        EPD_TRY(epd_cmd(0x13));
        EPD_TRY(ret = has_red_file ? file_send_plane(f, pb, false) : epd_fill(0x00, (size_t)pb));
        break;
    case EPD_CMD_DATA_DUAL_SSD:
        EPD_TRY(ret = file_send_dualssd(f, pb, has_red_file));
        break;
    case EPD_CMD_DATA_UC8159_INTERLEAVED:
        EPD_TRY(ret = file_send_uc8159_interleaved(f, pb, has_red_file));
        break;
    case EPD_CMD_DATA_JD796XX_2BPP:
        EPD_TRY(ret = file_send_jd796xx_2bpp(f, pb, has_red_file, has_yellow_file));
        break;
    case EPD_CMD_DATA_SSD2677_2BPP:
        EPD_TRY(ret = file_send_ssd2677_2bpp(f, pb, has_red_file, has_yellow_file));
        break;
    case EPD_CMD_DATA_E6_3IN7_6C:
        EPD_TRY(ret = file_send_e6_37_6c(f, pb, has_red_file, has_yellow_file,
                                 has_blue_file, has_green_file));
        break;
    case EPD_CMD_DATA_E6_GDEH037E01_4BPP:
        EPD_TRY(ret = file_send_e6_gdeh037e01(f, pb, has_red_file, has_yellow_file,
                                              has_blue_file, has_green_file));
        break;
    case EPD_CMD_DATA_EL073TF1_4BPP:
        EPD_TRY(ret = file_send_el073tf1(f, pb, has_red_file, has_yellow_file,
                                       has_blue_file, has_green_file));
        break;
    case EPD_CMD_DATA_AC073TC1_4BPP:
    case EPD_CMD_DATA_AC057TC1_4BPP:
        EPD_TRY(ret = file_send_acep7(f, pb));
        break;
    case EPD_CMD_DATA_UC8253_BW:
        EPD_TRY(epd_cmd(0x10));
        EPD_TRY(epd_fill(0xFF, (size_t)pb));
        if (fseek(f, 0, SEEK_SET) != 0)
            return epd_failure(ESP_FAIL);
        EPD_TRY(epd_cmd(0x13));
        EPD_TRY(ret = file_send_plane(f, pb, false));
        break;
    }

    if (ret == ESP_OK)
        EPD_TRY(d->refresh());
    return epd_failure(ret);

epd_fail:
    return epd_failure(epd_err);
}


static esp_err_t panel_fill_bw_red(uint8_t bw_byte, uint8_t red_byte, int pb)
{
    esp_err_t epd_err = ESP_OK;
    EPD_TRY(panel_ensure_ready());
    const epd_panel_desc_t *d = panel_desc();
    if (panel_is_ws426_bw()) EPD_TRY(ws426_prepare_full());
    if (d->cursor_home)
        EPD_TRY(d->cursor_home());

    const epd_plane_source_t source = { .fill = true, .bw_fill = bw_byte, .red_fill = red_byte };

    switch (d->data_mode) {
    case EPD_CMD_DATA_MIAOYUE_SSD1677:
        EPD_TRY(miaoyue_ssd1677_write_image(NULL, bw_byte));
        break;
    case EPD_CMD_DATA_EL057TD1_4BPP:
        EPD_TRY(el057td1_write_image(NULL, bw_byte));
        break;
    case EPD_CMD_DATA_24_26:
        if (panel_uses_hink_ssd1619_wire_format()) {
            if (d->has_red) {
                EPD_TRY(hink_ssd1619_write_plane(0x26, NULL, red_byte, false, pb));
                if (d->cursor_home)
                    EPD_TRY(d->cursor_home());
            }
            EPD_TRY(hink_ssd1619_write_plane(0x24, NULL, bw_byte, true, pb));
            break;
        }
        EPD_TRY(panel_write_standard_planes(&source, pb));
        break;
    case EPD_CMD_DATA_24_26_SSD16XX:
    case EPD_CMD_DATA_10_13:
        EPD_TRY(panel_write_standard_planes(&source, pb));
        break;
    case EPD_CMD_DATA_10_92_13:
    case EPD_CMD_DATA_UC81XX_REF:
        EPD_TRY(epd_cmd(0x91));
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(panel_write_plane(0x10, NULL, d->has_red ? bw_byte : 0xFF, false, pb));
        EPD_TRY(epd_cmd(0x92));
        EPD_TRY(epd_cmd(0x91));
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(panel_write_plane(0x13, NULL, d->has_red ? (uint8_t)~red_byte : bw_byte, false, pb));
        EPD_TRY(epd_cmd(0x92));
        break;
    case EPD_CMD_DATA_UC8179_75_BWR:
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(panel_write_plane(0x10, NULL, bw_byte, false, pb));
        EPD_TRY(ref_uc81xx_full_window());
        EPD_TRY(panel_write_plane(0x13, NULL, (uint8_t)~red_byte, false, pb));
        break;
    case EPD_CMD_DATA_10_13_INV_RED:
        EPD_TRY(panel_write_plane(0x10, NULL, bw_byte, false, pb));
        EPD_TRY(panel_write_plane(0x13, NULL, (uint8_t)~red_byte, false, pb));
        break;
    case EPD_CMD_DATA_10_13_DUMMY:
        EPD_TRY(epd_dat(0x00));
        EPD_TRY(panel_write_plane(0x10, NULL, bw_byte, false, pb));
        EPD_TRY(panel_write_plane(0x13, NULL, d->has_red ? red_byte : bw_byte, false, pb));
        break;
    case EPD_CMD_DATA_10_13_INV_BLACK_DUMMY:
        EPD_TRY(epd_dat(0x00));
        EPD_TRY(panel_write_plane(0x10, NULL, (uint8_t)~bw_byte, false, pb));
        EPD_TRY(panel_write_plane(0x13, NULL, red_byte, false, pb));
        break;
    case EPD_CMD_DATA_DUAL_SSD:
        EPD_TRY(panel_write_dualssd_data(NULL, NULL, bw_byte, red_byte));
        break;
    case EPD_CMD_DATA_UC8159_INTERLEAVED:
        EPD_TRY(panel_write_uc8159_interleaved(NULL, NULL, bw_byte, red_byte));
        break;
    case EPD_CMD_DATA_JD796XX_2BPP:
        EPD_TRY(panel_write_jd796xx_2bpp(NULL, NULL, NULL, bw_byte, red_byte, 0x00));
        break;
    case EPD_CMD_DATA_SSD2677_2BPP:
        EPD_TRY(panel_write_ssd2677_2bpp(NULL, NULL, NULL, bw_byte, red_byte, 0x00));
        break;
    case EPD_CMD_DATA_E6_3IN7_6C:
        EPD_TRY(panel_write_e6_37_6c(NULL, NULL, NULL, NULL, NULL,
                             bw_byte, red_byte, 0x00, 0x00, 0x00));
        break;
    case EPD_CMD_DATA_E6_GDEH037E01_4BPP:
        EPD_TRY(panel_write_e6_gdeh037e01_4bpp(NULL, NULL, NULL, NULL, NULL,
                                               bw_byte, red_byte, 0x00, 0x00, 0x00));
        break;
    case EPD_CMD_DATA_EL073TF1_4BPP:
        EPD_TRY(panel_write_el073tf1(NULL, NULL, NULL, NULL, NULL, bw_byte, red_byte));
        break;
    case EPD_CMD_DATA_AC073TC1_4BPP:
        EPD_TRY(panel_write_ac073tc1(NULL, NULL, NULL, NULL, NULL, NULL, bw_byte, red_byte));
        break;
    case EPD_CMD_DATA_AC057TC1_4BPP:
        EPD_TRY(panel_write_ac057tc1(NULL, NULL, NULL, NULL, NULL, NULL, bw_byte, red_byte));
        break;
    case EPD_CMD_DATA_UC8253_BW:
        EPD_TRY(panel_write_plane(0x10,
                          previous_bw_matches_current_panel() ? s_previous_bw : NULL,
                          0xFF, false, pb));
        EPD_TRY(panel_write_plane(0x13, NULL, bw_byte, false, pb));
        break;
    }

    EPD_TRY(d->refresh());
    if (panel_is_uc8253_37()) {
        if (previous_bw_fill(bw_byte, pb))
            s_uc8253_partial_refresh_count = 0;
        else
            previous_bw_invalidate();
    }
    if (panel_is_uc8179_75_bwr()) {
        if (previous_bw_fill(bw_byte, pb)) {
            s_uc8179_red_signature = plane_signature(NULL, pb, red_byte);
            s_uc8179_red_signature_valid = true;
            s_uc8179_partial_refresh_count = 0;
        } else {
            previous_bw_invalidate();
        }
    }

    return ESP_OK;

epd_fail:
    return epd_failure(epd_err);
}
