static void test_hink_e075a07_reference(void)
{
    const epd_panel_t panel=EPD_PANEL_HINK_E075A07_A0_BWR;
    const size_t pb=58080,bytes=116160;
    uint8_t *bw=malloc(pb),*red=malloc(pb),*actual=malloc(bytes);
    assert(bw&&red&&actual);
    /* Per-row variation plus first/last pixels detect row, byte and plane mistakes. */
    for(size_t i=0;i<pb;++i){bw[i]=(uint8_t)(i*31u+i/110);red[i]=(uint8_t)(i*13u+i/110);}
    bw[0]=0x7F;red[0]=0x40;bw[109]=0xFE;red[109]=0x01;
    bw[110]=0x3F;red[110]=0x80;bw[pb-1]=0xFC;red[pb-1]=0x01;
    fb_t fb={.width=880,.height=528,.row_bytes=110,.plane_bytes=58080,.black=bw,.red=red};
    reset_fake(panel);wire_capture=actual;wire_capacity=bytes;refresh_duration_ms=25000;
    assert(epd_width()==880&&epd_height()==528&&epd_plane_bytes()==58080&&epd_has_red()&&!epd_has_yellow());
    assert(epd_refresh_capabilities()==EPD_REFRESH_CAP_FULL&&epd_panel_default_busy_idle(panel)==0);
    epd_image_profile_t p;assert(epd_panel_image_profile(panel,&p)&&!strcmp(p.id,"coverage-three-v1")&&!strcmp(p.color_type,"bwr"));
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    assert(wire_length==bytes&&!memcmp(actual,bw,pb)&&!memcmp(actual+pb,red,pb));
    assert(data_bytes_by_cmd[0x24]==pb&&data_bytes_by_cmd[0x26]==pb);
    assert(complete_count==1&&refreshes==1&&!alloc_count&&!s_panel_seq_done&&now_ms>=25000);
    const uint8_t commands[]={0x12,0x46,0x47,0x0C,0x01,0x11,0x44,0x45,0x4E,0x4F,0x3C,0x18,0x22,0x20,
                              0x11,0x44,0x45,0x4E,0x4F,0x24,0x11,0x44,0x45,0x4E,0x4F,0x26,0x22,0x20,0x10};
    assert(command_count==sizeof(commands)&&!memcmp(command_trace,commands,sizeof(commands)));
    const uint8_t booster[]={0xAE,0xC7,0xC3,0xC0,0x40},mux[]={0x0F,0x02,0};
    const uint8_t xarea[]={0,0,0x6F,3},yarea[]={0,0,0x0F,2};
    assert(!memcmp(first_data_by_cmd[0x0C],booster,5)&&!memcmp(first_data_by_cmd[0x01],mux,3));
    assert(first_data_by_cmd[0x46][0]==0xF7&&first_data_by_cmd[0x47][0]==0xF7);
    assert(!memcmp(first_data_by_cmd[0x44],xarea,4)&&!memcmp(first_data_by_cmd[0x45],yarea,4));
    assert(first_data_count[0x4E]>=2&&first_data_by_cmd[0x4E][0]==0&&first_data_by_cmd[0x4E][1]==0);
    assert(first_data_count[0x4F]>=2&&first_data_by_cmd[0x4F][0]==0&&first_data_by_cmd[0x4F][1]==0);
    assert(first_data_by_cmd[0x11][0]==3&&first_data_by_cmd[0x3C][0]==1&&first_data_by_cmd[0x18][0]==0x80);
    assert(first_data_count[0x22]==2&&first_data_by_cmd[0x22][0]==0xB1&&first_data_by_cmd[0x22][1]==0xC7);
    assert(first_data_count[0x10]==1&&first_data_by_cmd[0x10][0]==1);
    assert(reset_times[1]-reset_times[0]>=200&&reset_times[2]-reset_times[1]>=2);
    const int transfers=spi_calls,before=resets;
    wire_length=0;
    assert(epd_display_from_buffer(&fb)==ESP_OK&&resets>before&&wire_length==bytes&&!memcmp(actual,bw,pb)&&!memcmp(actual+pb,red,pb));
    for(int ink=0;ink<3;++ink){
        memset(bw,ink==1?0:0xFF,pb);memset(red,ink==2?0xFF:0,pb);
        reset_fake(panel);wire_capture=actual;wire_capacity=bytes;
        assert(epd_display_from_buffer(&fb)==ESP_OK&&wire_length==bytes);
        for(size_t i=0;i<pb;++i){assert(actual[i]==(ink==1?0:0xFF));assert(actual[pb+i]==(ink==2?0xFF:0));}
    }
    for(size_t i=0;i<pb;++i){bw[i]=(uint8_t)(i*29u+i/110);red[i]=(uint8_t)(i*43u);}
    const char *path="epd-hink-e075a07.raw";
    for(int planes=1;planes<=2;++planes){
        FILE *f=fopen(path,"wb");assert(f);assert(fwrite(bw,1,pb,f)==pb);
        if(planes==2)assert(fwrite(red,1,pb,f)==pb);
        assert(!fclose(f));reset_fake(panel);wire_capture=actual;wire_capacity=bytes;
        assert(epd_display_from_file(path)==ESP_OK&&wire_length==bytes&&!memcmp(actual,bw,pb));
        for(size_t i=0;i<pb;++i)assert(actual[pb+i]==(planes==2?red[i]:0));
        assert(!alloc_count);
    }
    assert(!remove(path));
    /* Sample init, both planes, refresh and sleep transport failures. */
    const int faults[]={1,2,transfers/3,transfers*2/3,transfers-2,transfers};
    for(size_t i=0;i<sizeof(faults)/sizeof(faults[0]);++i){
        reset_fake(panel);fail_spi_at=faults[i];
        assert_failed(epd_display_from_buffer(&fb),SPI_FAULT);assert(!alloc_count);
    }
    reset_fake(panel);fail_gpio_at=1;assert_failed(epd_display_from_buffer(&fb),GPIO_FAULT);
    reset_fake(panel);fail_alloc_at=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_NO_MEM);
    reset_fake(panel);busy_mode=BUSY_STUCK;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(!data_bytes_by_cmd[0x24]&&!first_data_count[0x10]);
    reset_fake(panel);stuck_on_refresh=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(now_ms>=60000&&!first_data_count[0x10]&&!alloc_count);
    reset_fake(panel);missing_on_refresh=1;assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x10]);
    reset_fake(panel);fb_t *cancelled=fb_create();assert(cancelled);change_epoch_on_take=true;
    assert(epd_display_fb_free_mode_epoch(cancelled,EPD_REFRESH_FULL,current_epoch)==ESP_ERR_INVALID_STATE);
    assert(!alloc_count&&!mutex_depth&&!spi_calls&&!complete_count);
    reset_fake(panel);saved_panel=panel;saved_idle=1;
    assert(epd_init()==ESP_OK&&epd_busy_idle_level()==0&&!refreshes);
    reset_fake(panel);fake_tick_ms=10;partial_tick_wakeup=true;
    esp_err_t tick_result=epd_display_from_buffer(&fb);
    /* A partial 10ms tick can leave <2 ticks of a minimum wait, followed
     * immediately by the 2ms reset pulse. Long waits must still block. */
    if(tick_result!=ESP_OK||max_rom_since_block_us>22000)
        fprintf(stderr,"HINK 100Hz result=%x max_spin=%llu now_ms=%lld log=%s\n",tick_result,(unsigned long long)max_rom_since_block_us,(long long)now_ms,last_busy_log);
    assert(tick_result==ESP_OK&&max_rom_since_block_us<=22000&&rtos_block_calls>0);
    assert(reset_times[1]-reset_times[0]>=200&&reset_times[2]-reset_times[1]>=2);
    assert(s_specs[EPD_PANEL_REF_SSD1677_75_HD_BW].init==ref_ssd1677_init);
    assert(s_specs[EPD_PANEL_REF_SSD1677_75_HD_BW].refresh==ref_ssd16xx_refresh);
    free(actual);free(red);free(bw);
    puts("ID33 HINK: 880x528, both 58080-byte planes, red polarity, init/geometry, 25s refresh, sleep/wake and fault checks passed");
}
