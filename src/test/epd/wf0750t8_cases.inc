/* Independent pixel oracle: 1bpp input, 0/3 nibbles, left pixel first. */
static void wf0750t8_expected(uint8_t *dst, const uint8_t *bw)
{
    for (int y = 0; y < 384; ++y) for (int x = 0; x < 640; x += 2) {
        uint8_t out = 0;
        for (int k = 0; k < 2; ++k) {
            int p = x + k;
            out = (uint8_t)((out << 4) | ((bw[y * 80 + p / 8] & (0x80u >> (p % 8))) ? 3 : 0));
        }
        dst[y * 320 + x / 2] = out;
    }
}

static void test_wf0750t8_reference(void)
{
    const epd_panel_t panel = EPD_PANEL_VISIONPEAK_WF0750T8_BW;
    const size_t pb = 30720, bytes = 122880;
    uint8_t *bw = malloc(pb), *expected = malloc(bytes), *actual = malloc(bytes);
    assert(bw && expected && actual);
    /* Borders, byte/row boundaries and different pixels in every row. */
    memset(bw, 0xFF, pb);
    for (int y = 0; y < 384; ++y) {
        bw[y * 80] = 0x7F;
        bw[y * 80 + 79] = 0xFE;
        bw[y * 80 + 1 + y % 78] = (uint8_t)(0x80u >> (y % 8));
    }
    memset(bw, 0, 80); memset(bw + pb - 80, 0, 80);
    wf0750t8_expected(expected, bw);
    fb_t fb = {.width=640,.height=384,.row_bytes=80,.plane_bytes=30720,.black=bw};
    reset_fake(panel);
    assert(epd_width() == 640 && epd_height() == 384 && epd_plane_bytes() == 30720);
    assert(!epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    epd_image_profile_t p;
    assert(epd_panel_image_profile(panel, &p) && !strcmp(p.id,"mono-v1") && !strcmp(p.color_type,"bw"));
    wire_capture = actual; wire_capacity = bytes;
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(complete_count == 1 && !s_panel_seq_done && !alloc_count);
    assert(wire_length == bytes && !memcmp(actual, expected, bytes));
    const uint8_t commands[] = {0x01,0x00,0x06,0x04,0x30,0x41,0x50,0x60,0x61,0x82,0xE5,0x10,0x12,0x02,0x07};
    assert(command_count == sizeof(commands) && !memcmp(command_trace,commands,sizeof(commands)));
    const uint8_t resolution[] = {0x02,0x80,0x01,0x80}, booster[] = {0xC7,0xCC,0x28};
    assert(!memcmp(first_data_by_cmd[0x61],resolution,sizeof(resolution)));
    assert(!memcmp(first_data_by_cmd[0x06],booster,sizeof(booster)));
    assert(first_data_count[0x01] == 2 && first_data_by_cmd[0x01][0] == 0x37 && first_data_by_cmd[0x01][1] == 0);
    assert(first_data_count[0x00] == 2 && first_data_by_cmd[0x00][0] == 0xCF && first_data_by_cmd[0x00][1] == 0x08);
    assert(first_data_by_cmd[0x30][0] == 0x3C && first_data_by_cmd[0x41][0] == 0);
    assert(first_data_by_cmd[0x50][0] == 0x77 && first_data_by_cmd[0x60][0] == 0x22);
    assert(first_data_by_cmd[0x82][0] == 0x1E && first_data_by_cmd[0xE5][0] == 3);
    assert(!first_data_count[0x12] && first_data_by_cmd[0x07][0] == 0xA5);
    assert(reset_trace_count >= 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 2);
    assert(max_rom_since_block_us <= 2000 && rtos_block_calls);
    const int transfers = spi_calls, before = resets;
    wire_length = 0;
    assert(epd_display_from_buffer(&fb) == ESP_OK && resets > before && !s_panel_seq_done);
    assert(wire_length == bytes && !memcmp(actual,expected,bytes));
    for (int black = 0; black < 2; ++black) {
        memset(bw, black ? 0 : 0xFF, pb);
        reset_fake(panel); wire_capture = actual; wire_capacity = bytes;
        assert(epd_display_from_buffer(&fb) == ESP_OK && wire_length == bytes);
        for (size_t i = 0; i < bytes; ++i) assert(actual[i] == (black ? 0 : 0x33));
    }
    const char *path = "epd-wf0750t8-frame.raw";
    for (size_t i = 0; i < pb; ++i) bw[i] = (uint8_t)(i * 37u + i / 80);
    wf0750t8_expected(expected,bw);
    FILE *f = fopen(path,"wb"); assert(f);
    assert(fwrite(bw,1,pb,f) == pb && !fclose(f));
    reset_fake(panel); wire_capture = actual; wire_capacity = bytes;
    assert(epd_display_from_file(path) == ESP_OK && wire_length == bytes && !memcmp(actual,expected,bytes) && !alloc_count);
    assert(!remove(path));
    const int faults[] = {1,2,transfers/2,transfers-2,transfers};
    for (size_t i = 0; i < sizeof(faults)/sizeof(faults[0]); ++i) {
        reset_fake(panel); fail_spi_at = faults[i];
        assert_failed(epd_display_from_buffer(&fb),SPI_FAULT); assert(!alloc_count);
    }
    reset_fake(panel); fail_gpio_at = 1;
    assert_failed(epd_display_from_buffer(&fb),GPIO_FAULT);
    reset_fake(panel); fail_alloc_at = 1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_NO_MEM); assert(!alloc_count);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(now_ms >= 45000 && !first_data_count[0x07] && !alloc_count);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07] && !alloc_count);
    reset_fake(panel); stuck_on_poweroff = 1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT); assert(!first_data_count[0x07]);
    reset_fake(panel); fb_t *cancelled = fb_create(); assert(cancelled);
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(cancelled,EPD_REFRESH_FULL,current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!spi_calls && !gpio_calls && !alloc_count && !mutex_depth && !complete_count);
    /* A previous panel's idle-low setting must not skip this reference's refresh. */
    reset_fake(panel); saved_panel = panel; saved_idle = 0;
    assert(epd_init() == ESP_OK && epd_busy_idle_level() == 1 && !refreshes);
    /* Reset delays remain valid at the ESP-IDF 100Hz tick rate too. */
    reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
    assert(epd_display_from_buffer(&fb) == ESP_OK);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 2);
    free(actual); free(expected); free(bw);
    puts("ID59: 640x384 frame/rows, 0/3 packing, pinned sequence, file parity, sleep/wake, BUSY/SPI/OOM/epoch and NVS checks passed");
}

static void wf0750_bwr_expected(uint8_t *dst, const uint8_t *bw, const uint8_t *red)
{
    for (int y=0; y<384; ++y) for (int x=0; x<640; x+=2) {
        uint8_t v=0;
        for (int k=0;k<2;++k) {
            int p=x+k, off=y*80+p/8; uint8_t mask=0x80u>>(p%8);
            uint8_t ink=red&&(red[off]&mask)?4:(bw[off]&mask)?3:0;
            v=(uint8_t)((v<<4)|ink);
        }
        dst[y*320+x/2]=v;
    }
}

static void test_wf0750_bwr_reference(void)
{
    const epd_panel_t panel=EPD_PANEL_VISIONPEAK_WF0750_BWR;
    const size_t pb=30720, bytes=122880;
    uint8_t *bw=malloc(pb),*red=malloc(pb),*expected=malloc(bytes),*actual=malloc(bytes);
    assert(bw&&red&&expected&&actual);
    for(size_t i=0;i<pb;++i){bw[i]=(uint8_t)(i*37u+i/80);red[i]=(uint8_t)(i*17u+i/80);}
    bw[0]=0x7E; red[0]=0x40; bw[79]=0xFE;red[79]=1;
    bw[80]=0x7F;red[80]=0x40; bw[pb-1]=0xFC;red[pb-1]=1;
    fb_t fb={.width=640,.height=384,.row_bytes=80,.plane_bytes=30720,.black=bw,.red=red};
    wf0750_bwr_expected(expected,bw,red);
    assert(expected[0]==0x04&&expected[319]==0x34&&expected[320]==0x04&&expected[bytes-1]==0x04);
    reset_fake(panel);wire_capture=actual;wire_capacity=bytes;
    assert(epd_has_red()&&!epd_has_yellow()&&epd_plane_bytes()==30720);
    assert(epd_refresh_capabilities()==EPD_REFRESH_CAP_FULL&&epd_panel_default_busy_idle(panel)==1);
    epd_image_profile_t p;assert(epd_panel_image_profile(panel,&p)&&!strcmp(p.id,"coverage-three-v1")&&!strcmp(p.color_type,"bwr"));
    refresh_duration_ms=35000;
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    assert(wire_length==bytes&&!memcmp(actual,expected,bytes)&&complete_count==1&&!alloc_count&&!s_panel_seq_done);
    const uint8_t commands[]={0x01,0x00,0x30,0x82,0x06,0x50,0x60,0x65,0x61,0xE5,0x10,0x04,0x12,0x02,0x07};
    assert(command_count==sizeof(commands)&&!memcmp(command_trace,commands,sizeof(commands)));
    const uint8_t booster[]={0xC7,0xCC,0x15},resolution[]={2,0x80,1,0x80};
    assert(!memcmp(first_data_by_cmd[0x06],booster,3)&&!memcmp(first_data_by_cmd[0x61],resolution,4));
    assert(first_data_count[0x01]==2&&first_data_by_cmd[0x01][0]==0x37&&first_data_by_cmd[0x01][1]==0);
    assert(first_data_count[0x00]==2&&first_data_by_cmd[0x00][0]==0xCF&&first_data_by_cmd[0x00][1]==8);
    assert(first_data_by_cmd[0x30][0]==0x3A&&first_data_by_cmd[0x82][0]==0x28);
    assert(first_data_by_cmd[0x50][0]==0x77&&first_data_by_cmd[0x60][0]==0x22);
    assert(first_data_by_cmd[0x65][0]==0&&first_data_by_cmd[0xE5][0]==3&&first_data_by_cmd[0x07][0]==0xA5);
    const int transfers=spi_calls,before=resets;
    wire_length=0;assert(epd_display_from_buffer(&fb)==ESP_OK&&resets>before&&wire_length==bytes&&!memcmp(actual,expected,bytes));
    /* Native white, black, red, and red overriding a stale black bit. */
    for(int ink=0;ink<4;++ink){
        memset(bw,ink==1||ink==3?0:0xFF,pb);memset(red,ink>=2?0xFF:0,pb);
        reset_fake(panel);wire_capture=actual;wire_capacity=bytes;
        assert(epd_display_from_buffer(&fb)==ESP_OK&&wire_length==bytes);
        for(size_t i=0;i<bytes;++i)assert(actual[i]==(ink>=2?0x44:ink==1?0:0x33));
    }
    const char *path="epd-wf0750-bwr.raw";
    for(size_t i=0;i<pb;++i){bw[i]=(uint8_t)(i*31u);red[i]=(uint8_t)(i*13u);}
    for(int planes=1;planes<=2;++planes){
        FILE *f=fopen(path,"wb");assert(f);assert(fwrite(bw,1,pb,f)==pb);
        if(planes==2)assert(fwrite(red,1,pb,f)==pb);
        assert(!fclose(f));
        wf0750_bwr_expected(expected,bw,planes==2?red:NULL);
        reset_fake(panel);wire_capture=actual;wire_capacity=bytes;
        assert(epd_display_from_file(path)==ESP_OK&&wire_length==bytes&&!memcmp(actual,expected,bytes)&&!alloc_count);
    }
    assert(!remove(path));
    for(int i=0;i<5;++i){
        const int faults[]={1,2,transfers/2,transfers-2,transfers};reset_fake(panel);fail_spi_at=faults[i];
        assert_failed(epd_display_from_buffer(&fb),SPI_FAULT);assert(!alloc_count);
    }
    reset_fake(panel);fail_alloc_at=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_NO_MEM);
    reset_fake(panel);fail_gpio_at=1;assert_failed(epd_display_from_buffer(&fb),GPIO_FAULT);
    reset_fake(panel);stuck_on_refresh=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(now_ms>=90000&&!first_data_count[0x07]&&!alloc_count);
    reset_fake(panel);missing_on_refresh=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    reset_fake(panel);stuck_on_poweroff=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07]&&!alloc_count);
    reset_fake(panel);fb_t *cancelled=fb_create();assert(cancelled);change_epoch_on_take=true;
    assert(epd_display_fb_free_mode_epoch(cancelled,EPD_REFRESH_FULL,current_epoch)==ESP_ERR_INVALID_STATE);
    assert(!alloc_count&&!mutex_depth&&!complete_count&&!spi_calls);
    reset_fake(panel);saved_panel=panel;saved_idle=0;
    assert(epd_init()==ESP_OK&&epd_busy_idle_level()==1&&!refreshes);
    reset_fake(panel);fake_tick_ms=10;partial_tick_wakeup=true;
    assert(epd_display_from_buffer(&fb)==ESP_OK);
    assert(reset_times[1]-reset_times[0]>=200&&reset_times[2]-reset_times[1]>=2);
    free(actual);free(expected);free(red);free(bw);
    puts("ID60: BWR native 0/3/4, color init/order, 35s refresh, raw parity, sleep/wake, faults and memory passed");
}
