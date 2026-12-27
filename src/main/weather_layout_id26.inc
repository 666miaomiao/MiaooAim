/* Gray weather elements for the native 400x300 ID26 framebuffer. */
static bool weather_icon_has_ink(const uint8_t *bitmap, int x, int y)
{
    return (unsigned)x < 48 && (unsigned)y < 48 && (bitmap[y*6 + x/8] & (0x80u >> (x%8)));
}

bool weather_layout_id26_icon(fb_t *fb, int x, int y, int code)
{
    if (!fb || !fb->photo_gray16) return false;
    const uint8_t *bitmap = qw_icon_bitmap(code, QW_ICON_LARGE_SIZE, NULL);
    if (!bitmap) return false;
    /* Resample the existing 48px glyph into a centered 42px glyph. In units
     * of 1/7 source pixel each output pixel covers exactly 8x8 units. */
    for (int dy = 0; dy < 42; ++dy) {
        for (int dx = 0; dx < 42; ++dx) {
            int ink = 0;
            int left = dx * 8, top = dy * 8;
            for (int sy = top / 7; sy <= (top + 7) / 7; ++sy) {
                int a = sy * 7 > top ? sy * 7 : top;
                int b = (sy + 1) * 7 < top + 8 ? (sy + 1) * 7 : top + 8;
                for (int sx = left / 7; sx <= (left + 7) / 7; ++sx) {
                    if (!weather_icon_has_ink(bitmap, sx, sy)) continue;
                    int l = sx * 7 > left ? sx * 7 : left;
                    int r = (sx + 1) * 7 < left + 8 ? (sx + 1) * 7 : left + 8;
                    bool inside = weather_icon_has_ink(bitmap, sx-1, sy) && weather_icon_has_ink(bitmap, sx+1, sy) &&
                                  weather_icon_has_ink(bitmap, sx, sy-1) && weather_icon_has_ink(bitmap, sx, sy+1);
                    ink += (inside ? 10 : 15) * (r - l) * (b - a);
                }
            }
            if (ink) fb_gray16_pixel(fb, x + 3 + dx, y + 3 + dy, 15 - (ink + 32) / 64);
        }
    }
    return true;
}

bool weather_layout_id26_hourly(fb_t *fb, const weather_data_t *data, int x, int y, int w)
{
    if (!fb || !fb->photo_gray16 || !data || data->hourly_count < 2 || data->hourly_count > 24)
        return false;
    weather_layout_trend_t series = {.count=data->hourly_count};
    for (int i = 0; i < series.count; ++i) {
        series.temp[i] = data->hourly[i].temp;
        memcpy(series.time[i], data->hourly[i].time, sizeof(series.time[i]));
    }
    int minute[25], low, high;
    if (!weather_trend_axis(&series, minute, &low, &high)) return false;

    int last = series.count - 1;
    int span = minute[last] - minute[0];
    int min_at = 0, max_at = 0;
    int px[24], py[24];
    const int base = y + 48;
    for (int i = 0; i <= last; ++i) {
        px[i] = x + 2 + (w - 5) * (minute[i] - minute[0]) / span;
        py[i] = base - 3 - (series.temp[i] - low) * 24 / (high - low);
        if (series.temp[i] < series.temp[min_at]) min_at = i;
        if (series.temp[i] > series.temp[max_at]) max_at = i;
    }
    const char *title = series.count == 24 && span == 23 * 60 ? "24小时气温" : "逐时气温";
    ui_draw_fixed_text(fb, x, y, title, COLOR_BLACK, 1);
    char extremes[48];
    if (min_at == max_at) snprintf(extremes, sizeof(extremes), "全段 %d°", series.temp[min_at]);
    else snprintf(extremes, sizeof(extremes), "低 %d°  高 %d°", series.temp[min_at], series.temp[max_at]);
    ui_draw_fixed_text(fb, x + w - ui_fixed_text_width(fb, extremes, 1), y, extremes, COLOR_BLACK, 1);

    for (int i = 1; i <= last; ++i) {
        int width = px[i] - px[i-1];
        if (!width) {
            int top = py[i] < py[i-1] ? py[i] : py[i-1];
            fb_vline(fb, px[i], top, abs(py[i] - py[i-1]) + 1, COLOR_BLACK);
            continue;
        }
        for (int col = px[i-1]; col < px[i] || (i == last && col == px[i]); ++col) {
            /* Signed fixed-point height at the column centre and its edges.
             * The edge span keeps steep changes connected. */
            int slope = (py[i] - py[i-1]) * 16;
            int centre = py[i-1] * 16 + slope * (col - px[i-1]) / width;
            int radius = 14 + abs(slope) / (2 * width);
            for (int row = y + 18; row <= base; ++row) {
                int distance = abs(16 * row - centre);
                int cover = radius + 8 - distance;
                int shade = 16 * row > centre ? 12 : 15;
                if (cover > 0) shade = cover >= 16 ? 0 : (shade * (16 - cover) + 8) / 16;
                if (shade < 15) fb_gray16_pixel(fb, col, row, shade);
            }
        }
    }
    fb_fill_rect(fb, px[min_at]-1, py[min_at]-1, 3, 3, COLOR_BLACK);
    if (max_at != min_at) fb_fill_rect(fb, px[max_at]-1, py[max_at]-1, 3, 3, COLOR_BLACK);
    ui_draw_fixed_text(fb, x, base + 2, series.time[0], COLOR_BLACK, 1);
    int right = x + w - ui_fixed_text_width(fb, series.time[last], 1);
    int mid = last / 2;
    int label_w = ui_fixed_text_width(fb, series.time[mid], 1);
    int mid_x = px[mid] - label_w / 2;
    if (mid_x > x + ui_fixed_text_width(fb, series.time[0], 1) + 5 && mid_x + label_w < right - 5)
        ui_draw_fixed_text(fb, mid_x, base + 2, series.time[mid], COLOR_BLACK, 1);
    ui_draw_fixed_text(fb, right, base + 2, series.time[last], COLOR_BLACK, 1);
    return true;
}
