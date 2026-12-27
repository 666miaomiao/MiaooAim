static void test_ac057tc1_cooperative_wait(void)
{
    const unsigned ticks_ms[] = {10, 1, 20};
    for (unsigned i=0; i<sizeof(ticks_ms)/sizeof(ticks_ms[0]); ++i) {
        for (int partial=0; partial<2; ++partial) {
            reset_fake(EPD_PANEL_AC057TC1_7C); fake_tick_ms=ticks_ms[i]; partial_tick_wakeup=partial;
            busy_from=20; busy_until=30000;
            assert(ac057tc1_wait_level("refresh",1,true,120000)==ESP_OK);
            assert(esp_timer_get_time()>=30000000 && esp_timer_get_time()<30040000);
            assert(rtos_block_calls>0 && max_rom_since_block_us==0);
            assert(s_last_wait_saw_busy_phase && !spi_calls);

            reset_fake(EPD_PANEL_AC057TC1_7C); fake_tick_ms=ticks_ms[i]; partial_tick_wakeup=partial;
            busy_mode=BUSY_IDLE;
            assert(ac057tc1_wait_level("refresh",1,true,120000)==ESP_ERR_TIMEOUT);
            assert(esp_timer_get_time()>=800000 && esp_timer_get_time()<840000);
            assert(rtos_block_calls>0 && max_rom_since_block_us==0 && !s_last_wait_saw_busy_phase);

            reset_fake(EPD_PANEL_AC057TC1_7C); fake_tick_ms=ticks_ms[i]; partial_tick_wakeup=partial;
            busy_mode=BUSY_STUCK;
            assert(ac057tc1_wait_level("refresh",1,true,120000)==ESP_ERR_TIMEOUT);
            assert(esp_timer_get_time()>=120000000 && esp_timer_get_time()<120040000);
            assert(rtos_block_calls>0 && max_rom_since_block_us==0 && !spi_calls);

            reset_fake(EPD_PANEL_AC057TC1_7C); fake_tick_ms=ticks_ms[i]; partial_tick_wakeup=partial;
            last_cmd=0x02; busy_from=250;
            assert(ac057tc1_wait_level("power-off",0,false,5000)==ESP_OK);
            assert(esp_timer_get_time()>=250000 && esp_timer_get_time()<290000);
            assert(rtos_block_calls>0 && max_rom_since_block_us==0);

            reset_fake(EPD_PANEL_AC057TC1_7C); fake_tick_ms=ticks_ms[i]; partial_tick_wakeup=partial;
            last_cmd=0x02; stuck_on_poweroff=1;
            assert(ac057tc1_wait_level("power-off",0,false,5000)==ESP_ERR_TIMEOUT);
            assert(esp_timer_get_time()>=5000000 && esp_timer_get_time()<5040000);
            assert(rtos_block_calls>0 && max_rom_since_block_us==0 && !spi_calls);
        }
    }
    puts("PASS AC057TC1 cooperative polling: 30s refresh, entry/release timeouts, POF LOW, 50/100/1000Hz and tick phase; zero ROM busy-wait");
}

static void test_ac057tc1_native_states(void)
{
    const size_t pb=33600,bytes=134400;
    uint8_t *plane=malloc(pb),*wire=malloc(bytes);assert(plane&&wire);
    memset(plane,255,pb);
    const uint8_t codes[]={0,1,3};
    const uint32_t expected_crc[]={0x6f0374a9,0x2fa3b7c8,0xaee2310a};
    for(unsigned k=0;k<3;++k){
        reset_fake(EPD_PANEL_AC057TC1_7C);wire_capture=wire;wire_capacity=bytes;
        assert(panel_write_ac057tc1(NULL,NULL,NULL,codes[k]==3?plane:NULL,NULL,NULL,codes[k]?255:0,0)==ESP_OK);
        assert(wire_length==bytes&&!alloc_count);
        for(size_t i=0;i<bytes;++i)assert(wire[i]==(uint8_t)((codes[k]<<4)|codes[k]));
        uint32_t crc=0;for(unsigned y=0;y<448;++y)crc=esp_rom_crc32_le(crc,wire+y*300,300);
        assert(crc==expected_crc[k]);
    }
    free(wire);free(plane);
    puts("PASS AC057 native full fields: black 00/6f0374a9, white 11/2fa3b7c8, blue 33/aee2310a");
}

static void test_ac057tc1_driver_selection(void)
{
    const epd_panel_t panel=EPD_PANEL_AC057TC1_7C;
    const char *id=NULL;
    reset_fake(panel);
    assert(epd_get_saved_ac057_driver(&id)==ESP_OK&&!strcmp(id,"ac057-waveshare-v3"));
    assert(epd_get_saved_ac057_driver(NULL)==ESP_ERR_INVALID_ARG);
    assert(!epd_ac057_driver_valid(NULL)&&!epd_ac057_driver_valid("unknown"));
    for(int choice=0;choice<AC057_DRIVER_COUNT;++choice){
        reset_fake(panel);
        assert(epd_save_panel_config_with_driver(panel,1,ac057_driver_ids[choice])==ESP_OK);
        assert(saved_record.ac057_driver==choice&&saved_ac057_driver==-1&&saved_driver==-1&&!spi_calls&&!gpio_calls);
        assert(atomic_load(&s_ac057_driver)==AC057_WAVESHARE);
        epd_load_panel_from_nvs();assert(atomic_load(&s_ac057_driver)==choice&&epd_get_panel()==panel);
        atomic_store(&s_ac057_driver,AC057_WAVESHARE);nvs_load_panel();
        assert(atomic_load(&s_ac057_driver)==choice);
        assert(epd_save_panel_config(EPD_PANEL_EL073TF1_E6,1)==ESP_OK&&saved_record.ac057_driver==choice);
        assert(epd_get_saved_ac057_driver(&id)==ESP_OK&&!strcmp(id,ac057_driver_ids[choice]));
    }
    reset_fake(panel);saved_ac057_driver=255;
    assert(epd_get_saved_ac057_driver(&id)==ESP_OK&&!strcmp(id,ac057_driver_ids[0]));
    reset_fake(panel);mutex_depth=1;
    assert(epd_save_panel_config_with_driver(panel,1,ac057_driver_ids[1])==ESP_ERR_INVALID_STATE&&!nvs_writes);mutex_depth=0;
    for(int fault=1;fault<=2;++fault){
        reset_fake(panel);if(fault==1)nvs_fail_write_at=1;else nvs_error_commit=ESP_FAIL;
        assert(epd_save_panel_config_with_driver(panel,1,ac057_driver_ids[1])==ESP_FAIL);
        assert(!mutex_depth&&!spi_calls&&atomic_load(&s_ac057_driver)==AC057_WAVESHARE);
    }
    reset_fake(panel);
    assert(epd_save_panel_config_with_driver(panel,1,ac073_driver_ids[0])==ESP_ERR_INVALID_ARG&&!nvs_writes);
    assert(epd_save_panel_config_with_driver(EPD_PANEL_AC073TC1_7C,1,ac057_driver_ids[1])==ESP_ERR_INVALID_ARG&&!nvs_writes);
    assert(epd_save_panel_config_with_driver(panel,1,ac057_driver_ids[1])==ESP_OK);
    assert(epd_lock_for_config_restart()&&mutex_depth==1&&!s_epd_ready&&config_lock_depth==1);nvs_config_unlock();xSemaphoreGive(s_epd_mutex);
    s_epd_ready=true;
    assert(epd_save_panel_config_with_driver(panel,1,ac057_driver_ids[0])==ESP_OK);
    assert(!epd_lock_for_config_restart()&&!mutex_depth&&s_epd_ready);
    puts("PASS AC057 driver selection: isolated NVS, boot-only activation, retained preferences, wrong-family rejection, failures and queued-restart revert");
}

static void test_ac057tc1_reference(void)
{
    test_ac057tc1_driver_selection();
    test_ac057tc1_native_states();
    test_ac057tc1_cooperative_wait();
    for(unsigned tick=1;tick<=20;tick=tick==1?10:tick==10?20:21)for(int mode=0;mode<3;++mode){
        reset_fake(EPD_PANEL_AC057TC1_7C);fake_tick_ms=tick;partial_tick_wakeup=true;
        last_cmd=0x02;busy_from=0;
        ac057_pof_release_ms=mode==0?-1:50;
        ac057_pof_high_duration_ms=mode==2?50:0;
        assert(ac057tc1_observe_power_off(300)==(mode==1));
        assert(esp_timer_get_time()>=300000&&esp_timer_get_time()<340000);
        assert(rtos_block_calls>0&&!rom_delay_us_total&&!spi_calls);
    }
    const epd_panel_t panel = EPD_PANEL_AC057TC1_7C;
    const size_t pb = 33600, bytes = 134400;
    uint8_t *planes = malloc(pb * 6), *actual = malloc(bytes), *expected = malloc(bytes);
    assert(planes && actual && expected);
    memset(planes, 0, pb * 6); memset(planes, 255, pb); memset(expected, 0x11, bytes);
    const unsigned plane_for_code[] = {0, 0, 4, 3, 1, 2, 5};
    for (int y = 0; y < 448; ++y) for (int x = 0; x < 600; ++x) {
        unsigned code = (x + y) % 7;
        size_t off = (size_t)y * 75 + x / 8;
        uint8_t bit = 0x80u >> (x & 7);
        if (code == 0) planes[off] &= (uint8_t)~bit;
        else if (code != 1) planes[pb * plane_for_code[code] + off] |= bit;
        size_t wire = (size_t)y * 300 + x / 2;
        if (!(x & 1)) expected[wire] = (uint8_t)(code << 4);
        else expected[wire] |= code;
    }
    fb_t fb = {.width=600,.height=448,.row_bytes=75,.plane_bytes=33600,
        .black=planes,.red=planes+pb,.yellow=planes+pb*2,.blue=planes+pb*3,
        .green=planes+pb*4,.orange=planes+pb*5};
    reset_fake(panel);
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel,&profile) && !strcmp(profile.id,"ac057tc1-7c-v1"));
    assert(!strcmp(profile.color_type,"e7") && profile.width==600 && profile.height==448);
    assert(epd_panel_has_full_color(panel) && epd_panel_has_seven_color(panel));
    assert(epd_refresh_capabilities()==EPD_REFRESH_CAP_FULL);
    wire_capture=actual; wire_capacity=bytes; refresh_duration_ms=30000;
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    assert(wire_length==bytes && !memcmp(actual,expected,bytes) && !alloc_count && complete_count==1);
    assert(!s_panel_seq_done && peak_dma_bytes<=4096);
    const uint8_t sequence[]={0x00,0x01,0x03,0x06,0x30,0x41,0x50,0x60,0x61,0xe3,0x50,0x61,0x10,0x04,0x12,0x02,0x07};
    assert(command_count==sizeof(sequence) && !memcmp(command_trace,sequence,sizeof(sequence)));
    assert(first_data_count[0x01]==4 && !memcmp(first_data_by_cmd[0x01],"\x37\x00\x23\x23",4));
    assert(first_data_count[0x06]==3 && !memcmp(first_data_by_cmd[0x06],"\xc7\xc7\x1d",3));
    assert(first_data_by_cmd[0x30][0]==0x39 && first_data_by_cmd[0x50][0]==0x37);
    assert(first_data_by_cmd[0x60][0]==0x22 && first_data_by_cmd[0xe3][0]==0xaa);
    assert(!data_bytes_by_cmd[0x04]&&!data_bytes_by_cmd[0x12]&&!data_bytes_by_cmd[0x02]);
    assert(first_data_by_cmd[0x07][0]==0xa5 && !data_bytes_by_cmd[0x82]);
    int transfers=spi_calls;
    wire_length=0; int before=resets;
    assert(epd_display_from_buffer(&fb)==ESP_OK && resets>before && !memcmp(actual,expected,bytes));
    for (unsigned tick=1;tick<=10;tick+=9) {
        reset_fake(panel); fake_tick_ms=tick; partial_tick_wakeup=true;
        assert(ac057tc1_init()==ESP_OK && reset_trace_count==3);
        assert(reset_times[1]-reset_times[0]>=200 && reset_times[2]-reset_times[1]>=2);
    }
    const int faults[]={1,9,transfers/2,transfers-1};
    for (unsigned i=0;i<sizeof(faults)/sizeof(faults[0]);++i) {
        reset_fake(panel); fail_spi_at=faults[i]; refresh_duration_ms=30000;
        assert_failed(epd_display_from_buffer(&fb),SPI_FAULT); assert(!alloc_count);
    }
    reset_fake(panel); fail_alloc_at=1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_NO_MEM); assert(!refreshes&&!alloc_count);
    reset_fake(panel); stuck_on_refresh=1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT); assert(!complete_count&&!alloc_count);
    reset_fake(panel); missing_on_refresh=1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT); assert(!complete_count&&!alloc_count);
    reset_fake(panel); stuck_on_poweroff=1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(!complete_count&&!data_bytes_by_cmd[0x07]&&!alloc_count);
    reset_fake(panel); busy_mode=BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT); assert(!spi_calls&&!alloc_count);
    const char *path="ac057-test.raw";
    for (int count=1;count<=6;++count) {
        FILE *f=fopen(path,"wb"); assert(f && fwrite(planes,pb,count,f)==(size_t)count); fclose(f);
        reset_fake(panel); wire_capture=actual; wire_capacity=bytes;
        f=fopen(path,"rb"); assert(f); assert(panel_ensure_ready()==ESP_OK);
        assert(file_send_acep7(f,33600)==ESP_OK && wire_length==bytes && !alloc_count); fclose(f);
        if(count==6) assert(!memcmp(actual,expected,bytes));
    }
    FILE *f=fopen(path,"ab"); assert(f); fputc(0,f); fclose(f);
    reset_fake(panel); f=fopen(path,"rb"); assert(f);
    assert(file_send_acep7(f,33600)==ESP_ERR_INVALID_SIZE&&!spi_calls&&!alloc_count); fclose(f); remove(path);
    reset_fake(panel); wire_capture=actual; wire_capacity=bytes;
    assert(epd_clear_screen()==ESP_OK && refreshes==1 && wire_length==bytes);
    for(size_t i=0;i<bytes;++i)assert(actual[i]==0x11);
    reset_fake(panel); assert(epd_display_test_pattern()==ESP_OK && data_bytes_by_cmd[0x10]==bytes);
    reset_fake(panel); fb_t *owned=fb_create(); assert(owned); change_epoch_on_take=true;
    assert(epd_display_fb_free_mode_epoch(owned,EPD_REFRESH_FULL,current_epoch)==ESP_ERR_INVALID_STATE&&!spi_calls&&!alloc_count);
    reset_fake(panel);atomic_store(&s_ac057_driver,AC057_ZEPHYR_INIT);
    wire_capture=actual;wire_capacity=bytes;refresh_duration_ms=30000;
    assert(epd_display_from_buffer(&fb)==ESP_OK&&wire_length==bytes&&!memcmp(actual,expected,bytes)&&!alloc_count);
    const uint8_t candidate[]={0x00,0x01,0x03,0x06,0x41,0x50,0x60,0x61,0xe3,0x50,0x61,0x10,0x04,0x12,0x02,0x07};
    assert(command_count==sizeof(candidate)&&!memcmp(command_trace,candidate,sizeof(candidate)));
    assert(first_data_count[0x01]==4&&!memcmp(first_data_by_cmd[0x01],"\x37\x00\x05\x05",4));
    assert(first_data_by_cmd[0x60][0]==0x20&&!data_bytes_by_cmd[0x30]&&!data_bytes_by_cmd[0x82]);
    assert(first_data_by_cmd[0x50][0]==0x37&&complete_count==1&&!s_panel_seq_done);
    const int candidate_transfers=spi_calls;
    for(int fault=0;fault<3;++fault){
        reset_fake(panel);atomic_store(&s_ac057_driver,AC057_ZEPHYR_INIT);refresh_duration_ms=30000;
        if(fault==0)fail_spi_at=candidate_transfers-1;
        else if(fault==1)fail_alloc_at=1;
        else stuck_on_refresh=1;
        assert_failed(epd_display_from_buffer(&fb),fault==0?SPI_FAULT:fault==1?ESP_ERR_NO_MEM:ESP_ERR_TIMEOUT);
        assert(!alloc_count&&!complete_count);
    }
    free(expected); free(actual); free(planes);
    puts("PASS AC057TC1: native 7 inks, row boundaries, independent reference registers, PON/DRF high and POF low, sleep, raw/clear/diagnostic, errors and cancellation");
}
