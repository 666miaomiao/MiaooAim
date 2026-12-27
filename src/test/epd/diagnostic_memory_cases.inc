static unsigned diagnostic_plane_count(void)
{
    if(s_panel==EPD_PANEL_HUAWEI_398_A0_BWRY)return 0; /* Existing streamed row map. */
    return 1u+epd_has_red()+epd_has_yellow()+2u*panel_is_e6_6c()+epd_panel_has_seven_color(s_panel);
}

static void constrained_diagnostic_heap(void)
{
    internal_budget=8192;
    dma_budget=8192;
    largest_dma_limit=4096;
}

static void test_all_diagnostic_memory(void)
{
    unsigned checked=0;
    for(int id=0;id<EPD_PANEL_COUNT;id++){
        if(!panel_valid(id))continue;
        reset_fake(id);
        assert(epd_display_test_pattern()==ESP_OK);
        uint32_t expected=stream_hash;
        int expected_refreshes=refreshes;
        previous_bw_release();assert(!alloc_count&&!mutex_depth);
        for(int fallback=0;fallback<2;fallback++){
            reset_fake(id);constrained_diagnostic_heap();
            /* Fallback checks a sufficient generic heap without external RAM. */
            if(fallback){reject_psram=true;internal_budget=1024*1024;}
            esp_err_t err=epd_display_test_pattern();
            if(err!=ESP_OK)fprintf(stderr,"diagnostic memory panel=%d fallback=%d error=%x log=%s\n",id,fallback,err,last_alloc_log);
            assert(err==ESP_OK&&stream_hash==expected&&refreshes==expected_refreshes);
            assert(!large_dma_requests&&peak_dma_bytes<=8192);
            if(!fallback&&diagnostic_plane_count()){
                assert(first_spi_psram_bytes==(size_t)epd_plane_bytes()*diagnostic_plane_count());
                assert(!first_spi_internal_bytes);
            }
            previous_bw_release();assert(!alloc_count&&!mutex_depth);
            checked++;
        }
        reset_fake(id);
        unsigned planes=diagnostic_plane_count();
        for(unsigned stage=1;stage<=planes;stage++){
            reset_fake(id);fail_alloc_from=stage;
            assert_failed(epd_display_test_pattern(),ESP_ERR_NO_MEM);
            assert(!alloc_count&&!spi_calls&&!gpio_calls&&last_alloc_log[0]);
        }
        reset_fake(id);constrained_diagnostic_heap();largest_dma_limit=1;
        assert_failed(epd_display_test_pattern(),ESP_ERR_NO_MEM);
        previous_bw_release();assert(!alloc_count);
    }
    reset_fake(EPD_PANEL_ED057TC1_BWY);constrained_diagnostic_heap();reject_psram=true;
    assert_failed(epd_display_test_pattern(),ESP_ERR_NO_MEM);
    assert(!alloc_count&&!spi_calls&&!gpio_calls);
    assert(strstr(last_alloc_log,"pattern-black")&&strstr(last_alloc_log,"bytes=33600")&&strstr(last_alloc_log,"psram_free/largest=0/0"));
    reset_fake(EPD_PANEL_ED057TC1_BWY);constrained_diagnostic_heap();change_epoch_on_take=true;
    epd_ac073_diagnostic_t diag;
    assert(epd_display_test_pattern_diagnostic_epoch(&diag,current_epoch)==ESP_ERR_INVALID_STATE);
    assert(!alloc_calls&&!spi_calls&&!gpio_calls&&!mutex_depth&&!diag.sequence);
    printf("PASS diagnostic memory: %u panel/fallback paths, 8KiB internal/4KiB largest DMA, byte-identical commands/data, required planes, failures and cancellation\n",checked);
}

static void test_repair_diagnostic_memory(void)
{
    const epd_panel_t panels[]={0,10,30,37,44,48,50,54,55,56,57,58};
    for(unsigned i=0;i<sizeof(panels)/sizeof(panels[0]);i++){
        reset_fake(panels[i]);assert(epd_repair_ghosting(1,1)==ESP_OK);
        uint32_t expected=stream_hash;
        previous_bw_release();assert(!alloc_count&&!mutex_depth);
        reset_fake(panels[i]);constrained_diagnostic_heap();
        assert(epd_repair_ghosting(1,1)==ESP_OK&&stream_hash==expected);
        assert(!large_dma_requests&&peak_dma_bytes<=8192);
        unsigned planes=1u+epd_has_red()+epd_has_yellow();
        assert(first_spi_psram_bytes==(size_t)epd_plane_bytes()*planes);
        previous_bw_release();assert(!alloc_count&&!mutex_depth);
        for(unsigned stage=1;stage<=planes;stage++){
            reset_fake(panels[i]);fail_alloc_from=stage;
            assert_failed(epd_repair_ghosting(1,1),ESP_ERR_NO_MEM);
            assert(!spi_calls&&!gpio_calls&&!alloc_count&&last_alloc_log[0]);
        }
    }
    puts("PASS ghost repair memory: BW/BWR/BWY/4C/6C/7C required planes, constrained heap and all plane failures");
}

static void test_refresh_comparison_memory(void)
{
    const epd_panel_t panels[]={46,47,48};
    esp_err_t (*tests[])(epd_refresh_mode_t,epd_refresh_test_result_t *)={
        epd_uc8159_refresh_test,epd_ssd16xx_213_refresh_test,epd_gd7965_75_refresh_test};
    for(unsigned i=0;i<3;i++)for(int mode=EPD_REFRESH_FAST;mode<=EPD_REFRESH_PARTIAL;mode++){
        epd_refresh_test_result_t result;
        reset_fake(panels[i]);assert(tests[i](mode,&result)==ESP_OK);
        uint32_t expected=stream_hash;
        previous_bw_release();assert(!alloc_count);
        reset_fake(panels[i]);constrained_diagnostic_heap();
        assert(tests[i](mode,&result)==ESP_OK&&stream_hash==expected);
        assert(first_spi_psram_bytes==(size_t)epd_plane_bytes()*2&&!large_dma_requests&&peak_dma_bytes<=8192);
        previous_bw_release();assert(!alloc_count&&!mutex_depth);
        for(int stage=1;stage<=2;stage++){
            reset_fake(panels[i]);fail_alloc_from=stage;
            assert(tests[i](mode,&result)==ESP_ERR_NO_MEM);
            assert(!spi_calls&&!gpio_calls&&!alloc_count&&!mutex_depth&&last_alloc_log[0]);
        }
    }
    puts("PASS refresh comparison memory: all 3 supported panels and both modes, PSRAM baseline/changed buffers and cleanup");
}
