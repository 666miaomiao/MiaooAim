static int64_t ed057tc1_command_time(uint8_t cmd)
{
    for (size_t i = 0; i < command_count; ++i)
        if (command_trace[i] == cmd) return command_time_us[i];
    assert(!"missing command");
    return -1;
}

static void test_ed057tc1_reference_timing(void)
{
    /* Wake just before a tick boundary, as on CONFIG_FREERTOS_HZ=100. */
    const unsigned tick_ms[] = {1, 10};
    for (unsigned i = 0; i < sizeof(tick_ms) / sizeof(tick_ms[0]); ++i) {
        reset_fake(EPD_PANEL_ED057TC1_BWY);
        fake_tick_ms = tick_ms[i];
        partial_tick_wakeup = true;
        assert(ed057tc1_init() == ESP_OK);
        assert(reset_trace_count == 2 && reset_levels[0] == 0 && reset_levels[1] == 1);
        assert(reset_times[1] - reset_times[0] >= 10);
        assert(ed057tc1_command_time(0x01) - reset_times[1] * 1000 >= 10000);
        assert(power_on_idle_us >= 0 && esp_timer_get_time() - power_on_idle_us >= 200000);
        assert(ed057tc1_refresh() == ESP_OK);
        assert(refresh_idle_us >= 0 && ed057tc1_command_time(0x02) - refresh_idle_us >= 200000);
        assert(power_off_idle_us >= 0 && esp_timer_get_time() - power_off_idle_us >= 200000);
        assert(!s_panel_seq_done && !alloc_count);
    }
    puts("ID57 minimum reset and 200ms post-idle settling passed at 100/1000Hz");
}

static void test_ed057tc1_reference(void)
{
    test_ed057tc1_reference_timing();
    const epd_panel_t panel=EPD_PANEL_ED057TC1_BWY;
    const size_t pb=33600,bytes=134400;
    uint8_t *bw=malloc(pb),*yellow=calloc(pb,1),*red=malloc(pb);
    uint8_t *expected=malloc(bytes),*actual=malloc(bytes);
    assert(bw&&yellow&&red&&expected&&actual);
    memset(bw,255,pb);memset(red,255,pb);
    bw[0]=0x7f;yellow[0]=0x40;yellow[74]=1;bw[75]=0x7f;yellow[pb-1]=1;
    el057tr1_expected(expected,bw,yellow);
    fb_t fb={.width=600,.height=448,.row_bytes=75,.plane_bytes=33600,.black=bw,.red=red,.yellow=yellow};
    reset_fake(panel);
    epd_image_profile_t p;
    assert(epd_panel_image_profile(panel,&p)&&!strcmp(p.color_type,"bwy")&&!strcmp(p.id,"coverage-three-v1"));
    assert(!epd_has_red()&&epd_has_yellow()&&epd_refresh_capabilities()==EPD_REFRESH_CAP_FULL);
    assert(epd_panel_default_busy_idle(panel)==1);
    wire_capture=actual;wire_capacity=bytes;refresh_duration_ms=35000;data_stop_duration_ms=700;
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    assert(wire_length==bytes&&!memcmp(actual,expected,bytes)&&!alloc_count&&!s_panel_seq_done&&complete_count==1);
    assert(now_ms>=35000&&now_ms<50000);
    const uint8_t sequence[]={0x01,0x00,0x30,0x82,0x06,0x50,0x60,0x65,0x61,0xe5,0x04,0x10,0x11,0x12,0x02};
    size_t step=0;
    for(size_t i=0;i<command_count;i++)if(command_trace[i]!=0x71){assert(step<sizeof(sequence)&&command_trace[i]==sequence[step]);step++;}
    assert(step==sizeof(sequence)&&data_bytes_by_cmd[0x11]==0&&data_bytes_by_cmd[0x07]==0);
    assert(first_data_by_cmd[0x30][0]==0x3a&&first_data_by_cmd[0x82][0]==0x28);
    assert(first_data_by_cmd[0x06][2]==0x15&&first_data_by_cmd[0x65][0]==0&&first_data_by_cmd[0xe5][0]==3);
    assert(first_data_count[0x61]==4&&!memcmp(first_data_by_cmd[0x61],"\x02\x58\x01\xc0",4));
    int transfers=spi_calls,before=resets;wire_length=0;
    assert(epd_display_from_buffer(&fb)==ESP_OK&&resets>before&&wire_length==bytes&&!memcmp(actual,expected,bytes));
    const char *path="ed057tc1-test.raw";
    for(int planes=1;planes<=3;planes++){
        FILE *f=fopen(path,"wb");assert(f&&fwrite(bw,1,pb,f)==pb);
        if(planes==3)assert(fwrite(red,1,pb,f)==pb);
        if(planes>=2)assert(fwrite(yellow,1,pb,f)==pb);
        assert(!fclose(f));el057tr1_expected(expected,bw,planes>=2?yellow:NULL);
        reset_fake(panel);wire_capture=actual;wire_capacity=bytes;
        assert(epd_display_from_file(path)==ESP_OK&&wire_length==bytes&&!memcmp(actual,expected,bytes)&&!alloc_count);
    }
    FILE *f=fopen(path,"ab");assert(f);fputc(1,f);fclose(f);
    reset_fake(panel);assert(epd_display_from_file(path)==ESP_ERR_INVALID_SIZE&&!spi_calls&&!alloc_count);remove(path);
    const int faults[]={1,8,transfers/2,transfers-1};
    for(unsigned i=0;i<sizeof(faults)/sizeof(faults[0]);i++){
        reset_fake(panel);refresh_duration_ms=35000;data_stop_duration_ms=700;fail_spi_at=faults[i];assert_failed(epd_display_from_buffer(&fb),SPI_FAULT);assert(!alloc_count);
    }
    reset_fake(panel);fail_alloc_at=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_NO_MEM);assert(!alloc_count);
    reset_fake(panel);stuck_on_refresh=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);assert(now_ms>=90000&&!alloc_count);
    reset_fake(panel);missing_on_refresh=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);assert(!alloc_count);
    reset_fake(panel);stuck_on_data_stop=true;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(!refreshes&&now_ms>=90000&&!alloc_count&&strstr(last_busy_log,"stage=data-stop"));
    reset_fake(panel);stuck_on_poweroff=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);assert(!alloc_count);
    reset_fake(panel);fb_t *owned=fb_create();assert(owned);change_epoch_on_take=true;
    assert(epd_display_fb_free_mode_epoch(owned,EPD_REFRESH_FULL,current_epoch)==ESP_ERR_INVALID_STATE&&!spi_calls&&!alloc_count);
    reset_fake(panel);wire_capture=actual;wire_capacity=bytes;
    assert(epd_display_test_pattern()==ESP_OK&&wire_length==bytes&&!alloc_count);
    assert(actual[200*300+50]==0x00&&actual[200*300+150]==0x33&&actual[200*300+250]==0x44);
    reset_fake(panel);saved_panel=panel;saved_idle=0;epd_load_panel_from_nvs();
    assert(epd_get_panel()==panel&&epd_busy_idle_level()==0&&!nvs_writes);
    free(actual);free(expected);free(red);free(yellow);free(bw);
    puts("ID57 BWY: reference command sequence, yellow-only packing, raw formats, full-only, 35s BUSY, failure cleanup, diagnostic bars and NVS passed");
}
