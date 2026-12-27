/* ID8 official Display_Base / Display_Part contract. Geometry and payload
 * expectations below are independent of the production dirty-window helper. */
static unsigned p426_commands(uint8_t command)
{
    unsigned n=0;for(size_t i=0;i<command_count;i++)n+=command_trace[i]==command;return n;
}

static void p426_capture(uint8_t *wire)
{
    wire_capture=wire;wire_capacity=96000;wire_length=0;
    command_count=0;reset_trace_count=0;
    memset(data_bytes_by_cmd,0,sizeof(data_bytes_by_cmd));
    memset(first_data_by_cmd,0,sizeof(first_data_by_cmd));
    memset(first_data_count,0,sizeof(first_data_count));
}

static void p426_full_oracle(const uint8_t *wire,const uint8_t *expected)
{
    assert(wire_length==96000&&data_bytes_by_cmd[0x24]==48000&&data_bytes_by_cmd[0x26]==48000);
    assert(!memcmp(wire,expected,48000)&&!memcmp(wire+48000,expected,48000));
    assert(ssd_update_control==0xF7&&p426_commands(0x20)==1);
    assert(!s_ws426_partial_active&&!s_ws426_partial_count);
}

static void p426_window_oracle(void)
{
    const uint8_t xx[]={8,0,31,0},yy[]={100,0,106,0};
    assert(!memcmp(first_data_by_cmd[0x44],xx,sizeof(xx)));
    assert(!memcmp(first_data_by_cmd[0x45],yy,sizeof(yy)));
    assert(first_data_count[0x4E]==2&&first_data_by_cmd[0x4E][0]==8&&first_data_by_cmd[0x4E][1]==0);
    assert(first_data_count[0x4F]==2&&first_data_by_cmd[0x4F][0]==100&&first_data_by_cmd[0x4F][1]==0);
    assert(first_data_by_cmd[0x11][0]==3&&first_data_by_cmd[0x18][0]==0x80&&first_data_by_cmd[0x3C][0]==0x80);
    assert(first_data_by_cmd[0x22][0]==0xFF&&p426_commands(0x20)==1);
    assert(!p426_commands(0x12)&&!p426_commands(0x26)&&!p426_commands(0x32));
    assert(reset_trace_count==3&&reset_levels[0]==1&&reset_levels[1]==0&&reset_levels[2]==1);
    assert(reset_times[1]-reset_times[0]>=100&&reset_times[2]-reset_times[1]>=2);
    assert(command_time_us[0]/1000-reset_times[2]>=100);
}

static void p426_full_window_oracle(void)
{
    const uint8_t xx[]={0,0,0x1F,3},yy[]={0xDF,1,0,0};
    assert(!memcmp(first_data_by_cmd[0x44],xx,sizeof(xx)));
    assert(!memcmp(first_data_by_cmd[0x45],yy,sizeof(yy)));
    assert(first_data_by_cmd[0x11][0]==1&&ssd_update_control==0xF7);
}

static void p426_baseline(fb_t *fb,uint8_t *wire)
{
    reset_fake(EPD_PANEL_WS_426_BW);p426_capture(wire);
    memset(fb->black,255,48000);
    assert(epd_display_from_buffer_mode(fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    p426_full_oracle(wire,fb->black);p426_full_window_oracle();
    assert(previous_bw_matches_current_panel()&&s_panel_seq_done&&alloc_count==1);
    assert(complete_count==1&&!mutex_depth);
}

static void p426_mark_window(uint8_t *bw,uint8_t expected[21])
{
    for(int row=0;row<7;row++)for(int column=0;column<3;column++){
        uint8_t value=(uint8_t)(0x11+row*13+column*7);
        bw[(100+row)*100+1+column]=value;
        expected[row*3+column]=value;
    }
}

static void test_p426010_partial(void)
{
    uint8_t *bw=malloc(48000),*wire=malloc(96000);assert(bw&&wire);
    fb_t fb={.width=800,.height=480,.row_bytes=100,.plane_bytes=48000,.black=bw};
    uint8_t expected[21];
    p426_baseline(&fb,wire);
    assert(epd_refresh_capabilities()==(EPD_REFRESH_CAP_FULL|EPD_REFRESH_CAP_PARTIAL_BW));
    int full_spi=spi_calls,full_gpio=gpio_calls;
    p426_mark_window(bw,expected);p426_capture(wire);
    int before_spi=spi_calls,before_gpio=gpio_calls;
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    int partial_spi=spi_calls-before_spi,partial_gpio=gpio_calls-before_gpio;
    p426_window_oracle();
    assert(wire_length==21&&!memcmp(wire,expected,21)&&data_bytes_by_cmd[0x24]==21&&!data_bytes_by_cmd[0x26]);
    assert(s_ws426_partial_count==1&&s_ws426_partial_active&&complete_count==2&&alloc_count==1);
    assert(!memcmp(s_previous_bw,bw,48000));
    before_spi=spi_calls;before_gpio=gpio_calls;int before_complete=complete_count;
    p426_capture(wire);assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    assert(spi_calls==before_spi&&gpio_calls==before_gpio&&!wire_length&&complete_count==before_complete&&s_ws426_partial_count==1);

    /* Eight changed windows; the ninth changed frame rebuilds a full baseline. */
    for(unsigned i=2;i<=WS426_PARTIAL_REFRESH_LIMIT;i++){
        bw[10001]^=1;p426_capture(wire);
        assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
        assert(wire_length==1&&data_bytes_by_cmd[0x24]==1&&!data_bytes_by_cmd[0x26]);
        assert(ssd_update_control==0xFF&&p426_commands(0x20)==1&&s_ws426_partial_count==i);
    }
    before_spi=spi_calls;p426_capture(wire);
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK&&spi_calls==before_spi);
    assert(s_ws426_partial_count==WS426_PARTIAL_REFRESH_LIMIT);
    bw[10001]^=1;p426_capture(wire);
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    p426_full_oracle(wire,bw);p426_full_window_oracle();

    p426_baseline(&fb,wire);bw[0]=0;bw[47999]=0;p426_capture(wire);
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);p426_full_oracle(wire,bw);

    /* Manual/full, clear and diagnostic fill must leave the controller's full
     * window restored; none may stream 48000 bytes into the last dirty window. */
    for(int action=0;action<3;action++){
        p426_baseline(&fb,wire);p426_mark_window(bw,expected);p426_capture(wire);
        assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
        p426_capture(wire);
        if(action==0)assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_FULL)==ESP_OK);
        else if(action==1)assert(epd_clear_screen()==ESP_OK);
        else assert(epd_display_test_pattern()==ESP_OK);
        p426_full_window_oracle();assert(wire_length==96000&&!s_ws426_partial_active);
        if(action==0) p426_full_oracle(wire,bw);
        else if(action==1)for(size_t i=0;i<96000;i++)assert(wire[i]==255);
        p426_capture(wire);bw[20100]^=1;
        assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
        assert(previous_bw_matches_current_panel()&&!memcmp(s_previous_bw,bw,48000));
    }

    /* Controller initialized but the comparison image was lost. */
    p426_baseline(&fb,wire);p426_mark_window(bw,expected);p426_capture(wire);
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    s_previous_bw_valid=false;p426_capture(wire);
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    p426_full_oracle(wire,bw);p426_full_window_oracle();

    /* Cache failure does not falsely advertise a differential baseline. */
    reset_fake(EPD_PANEL_WS_426_BW);reject_psram=true;internal_budget=8192;p426_capture(wire);
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    p426_full_oracle(wire,bw);assert(!s_previous_bw_valid&&!s_previous_bw&&!alloc_count);
    bw[10000]^=1;p426_capture(wire);
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
    p426_full_oracle(wire,bw);assert(!s_previous_bw_valid&&!s_previous_bw&&!alloc_count);

    /* Complete framebuffer import uses the same bounded window path. */
    p426_baseline(&fb,wire);p426_mark_window(bw,expected);
    const char *path="epd-p426010-partial.raw";
    FILE *file=fopen(path,"wb");assert(file);assert(fwrite(bw,1,48000,file)==48000&&!fclose(file));
    p426_capture(wire);assert(epd_display_from_file_mode(path,EPD_REFRESH_PARTIAL)==ESP_OK);
    p426_window_oracle();assert(wire_length==21&&!memcmp(wire,expected,21)&&alloc_count==1);
    assert(!remove(path));

    for(int fault=1;fault<=partial_spi;fault++){
        p426_baseline(&fb,wire);p426_mark_window(bw,expected);p426_capture(wire);
        complete_count=0;fail_spi_at=spi_calls+fault;
        assert_failed(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL),SPI_FAULT);
        assert(!s_ws426_partial_active&&!s_ws426_partial_count&&alloc_count==1);
        fail_spi_at=0;injected=calls_after_error=0;p426_capture(wire);
        assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);
        p426_full_oracle(wire,bw);p426_full_window_oracle();
    }
    for(int fault=1;fault<=partial_gpio;fault++){
        p426_baseline(&fb,wire);p426_mark_window(bw,expected);p426_capture(wire);
        complete_count=0;fail_gpio_at=gpio_calls+fault;
        assert_failed(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL),GPIO_FAULT);
        assert(!s_ws426_partial_active&&alloc_count==1);
    }
    for(int fault=1;fault<=full_spi;fault++){
        reset_fake(EPD_PANEL_WS_426_BW);complete_count=0;fail_spi_at=fault;
        assert_failed(epd_display_from_buffer_mode(&fb,EPD_REFRESH_FULL),SPI_FAULT);
        assert(!s_ws426_partial_active&&!alloc_count);
    }
    for(int fault=1;fault<=full_gpio;fault++){
        reset_fake(EPD_PANEL_WS_426_BW);complete_count=0;fail_gpio_at=fault;
        assert_failed(epd_display_from_buffer_mode(&fb,EPD_REFRESH_FULL),GPIO_FAULT);
        assert(!s_ws426_partial_active&&!alloc_count);
    }

    p426_baseline(&fb,wire);p426_mark_window(bw,expected);p426_capture(wire);
    before_spi=spi_calls;before_gpio=gpio_calls;complete_count=0;fail_alloc_at=alloc_calls+1;
    assert_failed(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL),ESP_ERR_NO_MEM);
    assert(spi_calls==before_spi&&gpio_calls==before_gpio&&alloc_count==1);
    fail_alloc_at=0;p426_capture(wire);assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);p426_full_oracle(wire,bw);

    p426_baseline(&fb,wire);p426_mark_window(bw,expected);p426_capture(wire);
    complete_count=0;stuck_on_refresh=refreshes+1;
    assert_failed(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL),ESP_ERR_TIMEOUT);
    assert(!s_ws426_partial_active&&alloc_count==1);
    p426_baseline(&fb,wire);p426_mark_window(bw,expected);p426_capture(wire);
    complete_count=0;missing_on_refresh=refreshes+1;
    assert_failed(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL),ESP_ERR_TIMEOUT);
    assert(!s_ws426_partial_active&&alloc_count==1);

    p426_baseline(&fb,wire);p426_mark_window(bw,expected);p426_capture(wire);
    fake_tick_ms=10;partial_tick_wakeup=true;
    assert(epd_display_from_buffer_mode(&fb,EPD_REFRESH_PARTIAL)==ESP_OK);p426_window_oracle();
    assert(rtos_block_calls&&wire_length==21&&!memcmp(wire,expected,21));
    previous_bw_release();assert(!alloc_count&&!mutex_depth);
    free(wire);free(bw);
    printf("ID8 P426010: full 24+26/F7, aligned 21-byte FF window, unchanged no-op, 8-job maintenance, large area, file/fill recovery, %d SPI/%d GPIO fault points and 100Hz reset passed\n",full_spi+partial_spi,full_gpio+partial_gpio);
}
