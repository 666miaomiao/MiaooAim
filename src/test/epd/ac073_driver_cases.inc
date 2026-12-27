static void test_ac073tc1(void)
{
    atomic_store(&s_ac073_driver, runtime_driver_for_test);
    const size_t pb=48000, size=192000;
    const bool qc = !strcmp(epd_ac073_driver_id(),"p730010-qc-v0-adapter-v1");
    const uint8_t wire_ink[]={0,1,4,5,3,2,6};
    uint8_t *planes=calloc(6,pb), *expected=calloc(1,size), *actual=malloc(size);
    assert(planes&&expected&&actual);
    memset(planes,255,pb);
    for(int y=0;y<480;++y)for(int x=0;x<800;++x) {
        int ink=(x+y*3+y/7)%7;
        size_t offset=(size_t)y*100+x/8, dst=(size_t)y*400+x/2;
        uint8_t bit=0x80u>>(x&7);
        if(!ink)planes[offset]&=~bit;
        else if(ink>=2)planes[(ink-1)*pb+offset]|=bit;
        expected[dst]|=wire_ink[ink]<<((x&1)?0:4);
    }
    fb_t fb={.width=800,.height=480,.row_bytes=100,.plane_bytes=48000,
        .black=planes,.red=planes+pb,.yellow=planes+pb*2,.blue=planes+pb*3,.green=planes+pb*4,.orange=planes+pb*5};
    reset_fake(EPD_PANEL_AC073TC1_7C);
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(s_panel,&profile));
    assert(!strcmp(profile.id,"ac073tc1-7c-v1")&&!strcmp(profile.color_type,"e7"));
    assert(epd_busy_idle_level()==1&&epd_refresh_capabilities()==EPD_REFRESH_CAP_FULL);
    wire_capture=actual;wire_capacity=size;refresh_duration_ms=55000;
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    assert(wire_length==size&&!memcmp(actual,expected,size)&&complete_count==1&&refreshes==1);
    assert(ram_transactions == (qc ? size : 480));
    assert(largest_ram_transaction == (qc ? 1 : 400));
    assert(!strcmp(epd_ac073_transport_id(),qc?"qc-byte-spi-v1":"row-spi-2mhz-v1"));
    assert(epd_ac073_spi_hz() == (qc?250000:2000000));
    const uint8_t init[][8]={
        {0xAA,6,0x49,0x55,0x20,0x08,0x09,0x18},{0x01,6,0x3F,0,0x32,0x2A,0x0E,0x2A},
        {0x00,2,0x5F,0x69},{0x03,4,0,0x54,0,0x44},{0x05,4,0x40,0x1F,0x1F,0x2C},
        {0x06,4,0x6F,0x1F,0x1F,0x22},{0x08,4,0x6F,0x1F,0x1F,0x22},{0x13,2,0,4},
        {0x30,1,0x3C},{0x41,1,0},{0x50,1,0x3F},{0x60,2,2,0},
        {0x61,4,3,0x20,1,0xE0},{0x82,1,0x1E},{0x84,1,0},{0x86,1,0},
        {0xE3,1,0x2F},{0xE0,1,0},{0xE6,1,0}
    };
    for(size_t i=0;i<sizeof(init)/sizeof(init[0]);++i){
        assert(command_trace[i]==init[i][0]);
        assert(first_data_count[init[i][0]]==init[i][1]);
        if(epd_ac073_driver_experimental() && init[i][0]==0x06) {
            const uint8_t value[]={0x6F,0x1F,0x16,0x25};
            assert(!memcmp(first_data_by_cmd[0x06],value,4));continue;
        }
        if(epd_ac073_driver_experimental() && init[i][0]==0x30) {
            assert(first_data_by_cmd[0x30][0]==(qc?8:2));continue;
        }
        if(epd_ac073_driver_experimental() && init[i][0]==0x50) {
            assert(first_data_by_cmd[0x50][0]==(qc?0x3F:0x37));continue;
        }
        assert(!memcmp(first_data_by_cmd[init[i][0]],init[i]+2,init[i][1]));
    }
    if(qc) {
        assert(epd_ac073_driver_experimental()&&reset_trace_count==3);
        assert(reset_levels[0]==1&&reset_levels[1]==0&&reset_levels[2]==1);
        for(unsigned i=0;i<3;++i)assert(reset_times[i]==(int64_t)i*30);
    } else if(epd_ac073_driver_experimental()) {
        assert(!strcmp(epd_ac073_driver_id(),"ac073-inky-a-adapter-v1") && reset_trace_count==4);
        for(unsigned i=0;i<4;++i)assert(reset_levels[i]==(int)(i&1)&&reset_times[i]==(int64_t)i*100);
    } else {
        assert(!strcmp(epd_ac073_driver_id(),"ac073-waveshare-v1") && reset_trace_count==3);
        assert(reset_levels[0]==1&&reset_levels[1]==0&&reset_levels[2]==1);
        assert(reset_times[0]==0&&reset_times[1]==20&&reset_times[2]==25);
    }
    epd_ac073_diagnostic_t diag;
    assert(epd_ac073_diagnostic_get(&diag));
    assert(diag.sequence==1&&diag.frame_complete&&diag.frame_bytes==size&&diag.result==ESP_OK);
    assert(diag.frame_crc32==esp_rom_crc32_le(0,expected,size));
    assert(esp_rom_crc32_le(0,(const uint8_t *)"123456789",9)==0xCBF43926u);
    uint32_t counts[7]={0};
    for(size_t i=0;i<size;++i){counts[expected[i]>>4]++;counts[expected[i]&15]++;}
    assert(!memcmp(counts,diag.ink_pixels,sizeof(counts)));
    unsigned init_bytes = 0;
    for (size_t i=0;i<sizeof(init)/sizeof(init[0]);++i) init_bytes += 1 + init[i][1];
    assert(diag.init_us==(qc?91000u+2*init_bytes:epd_ac073_driver_experimental()?1300000u:75000u));
    const uint64_t settle=qc?1000:0;
    assert(diag.refresh_us==55000000u+settle+(qc?4:0));
    assert(diag.power_on_us==1000000u+settle+(qc?2:0));
    assert(diag.power_off_us==1000000u+settle+(qc?4:0));
    assert(diag.total_us==diag.init_us+diag.pack_us+diag.spi_us+diag.power_on_us+diag.refresh_us+diag.power_off_us+(qc?50004u:0));
    printf("AC073_COMPARE %08x %zu\n",diag.frame_crc32,size);
    const uint8_t tail[]={0x10,0x04,0x12,0x02,0x07};
    assert(!memcmp(command_trace+command_count-5,tail,5));
    assert(first_data_by_cmd[0x12][0]==0&&first_data_by_cmd[0x02][0]==0&&first_data_by_cmd[0x07][0]==0xA5);
    int previous_resets=resets;
    wire_length=0;
    assert(epd_display_from_buffer(&fb)==ESP_OK&&resets>previous_resets&&complete_count==2);
    assert(!memcmp(actual,expected,size)&&!alloc_count);
    assert(epd_ac073_diagnostic_get(&diag)&&diag.sequence==2&&diag.frame_crc32==esp_rom_crc32_le(0,expected,size));
    for(int count=1;count<=6;++count){
        FILE *f=tmpfile();assert(f&&fwrite(planes,1,pb*count,f)==pb*count);fflush(f);
        reset_fake(EPD_PANEL_AC073TC1_7C);wire_capture=actual;wire_capacity=size;
        assert(file_send_acep7(f,pb)==ESP_OK&&wire_length==size&&!alloc_count);
        for(size_t i=0;i<size;++i)for(int shift=0;shift<=4;shift+=4){
            int ink=(expected[i]>>shift)&15, plane=ink==4?1:ink==5?2:ink==3?3:ink==2?4:ink==6?5:0;
            if(plane>=count)ink=1;
            assert(((actual[i]>>shift)&15)==ink);
        }
        fclose(f);
    }
    FILE *f=tmpfile();assert(f);fputc(0,f);fflush(f);
    reset_fake(EPD_PANEL_AC073TC1_7C);
    assert(file_send_acep7(f,pb)==ESP_ERR_INVALID_SIZE&&!spi_calls&&!alloc_count);fclose(f);
    for(int fault=0;fault<7;++fault){
        reset_fake(EPD_PANEL_AC073TC1_7C);
        if(fault==0)missing_on_refresh=1;
        if(fault==1)stuck_on_refresh=1;
        if(fault==2)stuck_on_poweroff=1;
        if(fault==3)busy_mode=BUSY_STUCK;
        if(fault==4)fail_spi_at=80;
        if(fault==5)fail_alloc_from=1;
        if(fault==6)fail_gpio_at=3;
        assert_failed(epd_display_from_buffer(&fb),fault==4?SPI_FAULT:fault==5?ESP_ERR_NO_MEM:fault==6?GPIO_FAULT:ESP_ERR_TIMEOUT);
        assert(!alloc_count);
    }
    reset_fake(EPD_PANEL_AC073TC1_7C);
    fb_t *owned=fb_create();change_epoch_on_take=true;
    assert(epd_display_fb_free_mode_epoch(owned,EPD_REFRESH_FULL,current_epoch)==ESP_ERR_INVALID_STATE);
    assert(!alloc_count&&!spi_calls&&!complete_count);
    reset_fake(EPD_PANEL_AC073TC1_7C);wire_capture=actual;wire_capacity=size;
    assert(epd_clear_screen()==ESP_OK&&wire_length==size&&!alloc_count);
    for(size_t i=0;i<size;++i)assert(actual[i]==0x11);
    reset_fake(EPD_PANEL_AC073TC1_7C);wire_capture=actual;wire_capacity=size;
    assert(epd_display_test_pattern()==ESP_OK&&wire_length==size&&!alloc_count);
    unsigned colors=0;
    for(size_t i=0;i<size;++i){assert((actual[i]>>4)<7&&(actual[i]&15)<7);colors|=1u<<(actual[i]>>4);colors|=1u<<(actual[i]&15);}
    assert(colors==127);
    reset_fake(EPD_PANEL_AC073TC1_7C);probe_diag_during_busy=true;
    assert(epd_display_test_pattern_diagnostic_epoch(&diag,current_epoch)==ESP_OK);
    assert(diag.sequence==1&&diag.frame_complete&&busy_snapshot_checks>0&&!mutex_depth);
    assert(epd_ac073_diagnostic_get(&diag));
    /* An early allocation failure must replace, not re-report, the last good frame. */
    fail_alloc_from=alloc_calls+1;
    assert(epd_display_test_pattern_diagnostic_epoch(&diag,current_epoch)==ESP_ERR_NO_MEM);
    assert(diag.sequence==2&&!diag.frame_complete&&!diag.frame_bytes&&diag.result==ESP_ERR_NO_MEM);
    assert(epd_ac073_diagnostic_get(&diag)&&diag.result==ESP_ERR_NO_MEM);
    reset_fake(EPD_PANEL_AC073TC1_7C);change_epoch_on_take=true;
    memset(&diag,0xFF,sizeof(diag));
    assert(epd_display_test_pattern_diagnostic_epoch(&diag,current_epoch)==ESP_ERR_INVALID_STATE);
    assert(!diag.sequence&&!spi_calls&&!gpio_calls&&!alloc_count&&!mutex_depth);
    reset_fake(EPD_PANEL_AC073TC1_7C);fail_frame_row=2;
    assert_failed(epd_display_from_buffer(&fb),SPI_FAULT);
    assert(epd_ac073_diagnostic_get(&diag)&&diag.frame_bytes==400&&!diag.frame_complete&&diag.result==SPI_FAULT);
    assert(diag.frame_crc32==esp_rom_crc32_le(0,expected,400));
    reset_fake(EPD_PANEL_AC073TC1_7C);stuck_on_refresh=1;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(epd_ac073_diagnostic_get(&diag)&&diag.frame_complete&&diag.result==ESP_ERR_TIMEOUT);
    assert(diag.refresh_us>=120000000u&&!diag.power_off_us);
    if (qc) {
        reset_fake(EPD_PANEL_AC073TC1_7C);fail_frame_byte=517;
        assert_failed(epd_display_from_buffer(&fb),SPI_FAULT);
        assert(epd_ac073_diagnostic_get(&diag)&&diag.frame_bytes==400&&!diag.frame_complete);
        assert(data_bytes_by_cmd[0x10]==516&&diag.frame_crc32==esp_rom_crc32_le(0,expected,400));
    }
    assert(epd_set_panel(EPD_PANEL_EL073TF1_E6)==ESP_OK);
    assert(!epd_ac073_diagnostic_get(&diag));
    assert(epd_set_panel(EPD_PANEL_AC073TC1_7C)==ESP_OK);
    assert(!epd_ac073_diagnostic_get(&diag));
    assert(!epd_ac073_diagnostic_get(NULL));
    free(planes);free(expected);free(actual);
    puts("PASS AC073: official init, seven codes, row boundaries, legacy planes, refresh ordering, 55s BUSY, failures and epoch");
}

static void test_ac073_transport(void)
{
    for (int driver=0;driver<AC073_DRIVER_COUNT;++driver) {
        reset_fake(EPD_PANEL_AC073TC1_7C);
        atomic_store(&s_ac073_driver,driver);
        s_spi=NULL;
        assert(configure_spi_device()==ESP_OK && add_calls==1 && !remove_calls);
        assert(device_config.clock_speed_hz==(driver==AC073_QC?250000:2000000));
        assert(device_config.mode==0&&device_config.spics_io_num==PIN_EPD_CS);
        assert(device_config.flags==(driver==AC073_QC?SPI_DEVICE_HALFDUPLEX:0));
        assert(device_config.cs_ena_pretrans==(driver==AC073_QC?1u:0u));
        assert(device_config.cs_ena_posttrans==(driver==AC073_QC?2u:0u));
        assert(configure_spi_device()==ESP_OK&&add_calls==1);
    }
    reset_fake(EPD_PANEL_AC073TC1_7C);atomic_store(&s_ac073_driver,AC073_WAVESHARE);
    s_spi_qc_transport=false;
    atomic_store(&s_ac073_driver,AC073_QC);
    fail_remove=1;
    assert(configure_spi_device()==SPI_FAULT&&s_spi&&!add_calls);
    fail_remove=0;fail_add=1;
    assert(configure_spi_device()==SPI_FAULT&&!s_spi&&add_calls==1);
    fail_add=0;
    assert(configure_spi_device()==ESP_OK&&s_spi_qc_transport&&add_calls==2);
    assert(epd_set_panel(EPD_PANEL_EL073TF1_E6)==ESP_OK);
    assert(configure_spi_device()==ESP_OK&&!s_spi_qc_transport);
    assert(device_config.clock_speed_hz==2000000&&!device_config.flags&&!device_config.cs_ena_pretrans);
    puts("QC transport: inline 8-bit transactions, 250 kHz, CS setup/hold, recovery and ID54 isolation passed");
}

static void test_ac073_control_delay(void)
{
    const unsigned durations[] = {1,5,20,30,50,100,1000};
    for (unsigned tick=1;tick<=10;tick+=9) {
        for (unsigned partial=0;partial<2;++partial) {
            reset_fake(EPD_PANEL_AC073TC1_7C);
            fake_tick_ms=tick; partial_tick_wakeup=partial;
            if (tick==10) assert(pdMS_TO_TICKS(1)==0&&pdMS_TO_TICKS(5)==0);
            for (size_t i=0;i<sizeof(durations)/sizeof(durations[0]);++i) {
                int64_t before=esp_timer_get_time();
                ac073_delay_ms(durations[i]);
                assert(esp_timer_get_time()-before==(int64_t)durations[i]*1000);
            }
        }
    }
    reset_fake(EPD_PANEL_AC073TC1_7C);
    puts("AC073 control delays: 100/1000 Hz and partial first tick retain 1/5 ms pulses");
}

static void test_ac073_selection(void)
{
    const char *id = NULL;
    reset_fake(EPD_PANEL_AC073TC1_7C);
    assert(epd_get_saved_ac073_driver(&id) == ESP_OK);
    assert(!strcmp(id, ac073_driver_ids[AC073_DEFAULT_DRIVER]));
    assert(epd_get_saved_ac073_driver(NULL) == ESP_ERR_INVALID_ARG);
    assert(!epd_ac073_driver_valid(NULL) && !epd_ac073_driver_valid("unknown"));
    for (int selected = 0; selected < AC073_DRIVER_COUNT; ++selected) {
        assert(epd_ac073_driver_valid(ac073_driver_ids[selected]));
        reset_fake(EPD_PANEL_AC073TC1_7C);
        int active = atomic_load(&s_ac073_driver);
        assert(epd_save_panel_config_with_driver(s_panel, 1, ac073_driver_ids[selected]) == ESP_OK);
        assert(saved_record.ac073_driver == selected && saved_driver == -1 && !mutex_depth && !spi_calls && !gpio_calls);
        assert(atomic_load(&s_ac073_driver) == active);
        assert(epd_get_saved_ac073_driver(&id) == ESP_OK && !strcmp(id, ac073_driver_ids[selected]));
        nvs_load_panel();
        assert(atomic_load(&s_ac073_driver) == selected);
        assert(epd_set_panel(EPD_PANEL_EL073TF1_E6) == ESP_OK);
        assert(saved_record.ac073_driver == selected);
        assert(epd_save_panel_config(EPD_PANEL_EL073TF1_E6, 1) == ESP_OK && saved_record.ac073_driver == selected);
        assert(epd_save_panel_config_with_driver(EPD_PANEL_EL073TF1_E6, 1, id) == ESP_ERR_INVALID_ARG);
        assert(epd_set_panel(EPD_PANEL_AC073TC1_7C) == ESP_OK);
        nvs_load_panel();assert(atomic_load(&s_ac073_driver) == selected);
    }
    reset_fake(EPD_PANEL_AC073TC1_7C);
    assert(epd_save_panel_config_with_driver(s_panel, 1, "bogus") == ESP_ERR_INVALID_ARG && !nvs_writes);
    assert(epd_save_panel_config_with_driver(EPD_PANEL_COUNT, 1, NULL) == ESP_ERR_INVALID_ARG);
    mutex_depth = 1;
    assert(epd_save_panel_config_with_driver(s_panel, 1, ac073_driver_ids[AC073_QC]) == ESP_ERR_INVALID_STATE);
    assert(!nvs_writes && saved_driver < 0 && mutex_depth == 1);mutex_depth = 0;
    for (int stage = 0; stage < 3; ++stage) {
        reset_fake(EPD_PANEL_AC073TC1_7C);
        if (!stage) nvs_error_open = ESP_FAIL;
        else if (stage == 1) nvs_fail_write_at = 1;
        else nvs_error_commit = ESP_FAIL;
        assert(epd_save_panel_config_with_driver(s_panel, 1, ac073_driver_ids[AC073_QC]) == ESP_FAIL);
        assert(atomic_load(&s_ac073_driver) == runtime_driver_for_test && !mutex_depth && !spi_calls);
    }
    reset_fake(EPD_PANEL_AC073TC1_7C);saved_driver = 255;
    assert(epd_get_saved_ac073_driver(&id) == ESP_OK && !strcmp(id, ac073_driver_ids[AC073_DEFAULT_DRIVER]));
    nvs_load_panel();assert(atomic_load(&s_ac073_driver) == AC073_DEFAULT_DRIVER);
    nvs_error_read = ESP_FAIL;assert(epd_get_saved_ac073_driver(&id) == ESP_FAIL);
    nvs_load_panel();assert(atomic_load(&s_ac073_driver) == AC073_DEFAULT_DRIVER);
    reset_fake(EPD_PANEL_AC073TC1_7C);
    assert(!epd_lock_for_config_restart() && !mutex_depth && s_epd_ready);
    nvs_error_open = ESP_FAIL;
    assert(!epd_lock_for_config_restart() && !mutex_depth && s_epd_ready);
    nvs_error_open = 0;
    const int next = (runtime_driver_for_test + 1) % AC073_DRIVER_COUNT;
    assert(epd_save_panel_config_with_driver(s_panel, 1, ac073_driver_ids[next]) == ESP_OK);
    assert(epd_lock_for_config_restart() && mutex_depth == 1 && !s_epd_ready);
    assert(config_lock_depth == 1); nvs_config_unlock();
    xSemaphoreGive(s_epd_mutex);
    s_epd_ready = true;
    assert(epd_save_panel_config_with_driver(s_panel, 1, epd_ac073_driver_id()) == ESP_OK);
    assert(!epd_lock_for_config_restart() && !mutex_depth && s_epd_ready);
    puts("AC073 runtime selection: persistence, boot-only apply, busy and NVS errors passed");
}

static void test_packed_pattern_memory(void)
{
    const epd_panel_t panels[]={EPD_PANEL_EL073TF1_E6,EPD_PANEL_AC073TC1_7C};
    for(size_t i=0;i<sizeof(panels)/sizeof(panels[0]);++i) {
        reset_fake(panels[i]);dma_budget=65536;
        /* Reproduce the old resource assumption: two 48K DMA planes cannot fit,
         * even though ordinary/PSRAM allocations are still available. */
        void *first=heap_caps_malloc(48000,MALLOC_CAP_DMA);assert(first);
        assert(!heap_caps_malloc(48000,MALLOC_CAP_DMA));tracked_free(first);
        for(int fallback=0;fallback<2;++fallback) {
            reset_fake(panels[i]);dma_budget=65536;reject_psram=fallback;
            uint8_t *actual=malloc(192000);assert(actual);
            wire_capture=actual;wire_capacity=192000;
            assert(epd_display_test_pattern()==ESP_OK);
            assert(wire_length==192000&&!large_dma_requests&&!alloc_count&&!mutex_depth);
            assert(refreshes==1);
            free(actual);
        }
        for(int stage=1;stage<=(panels[i]==EPD_PANEL_AC073TC1_7C?6:5);++stage) {
            reset_fake(panels[i]);dma_budget=65536;fail_alloc_from=stage;
            assert_failed(epd_display_test_pattern(),ESP_ERR_NO_MEM);
            assert(!alloc_count&&!spi_calls&&!gpio_calls);
        }
    }
    puts("PASS: six/seven-color patterns use PSRAM/8bit planes with only row DMA; 64KiB DMA budget, fallback and every plane allocation failure");
}
