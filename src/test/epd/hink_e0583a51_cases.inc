/* HINK-E0583A51: the two monochrome RAM banks each contain 648*480/8
 * bytes. The oracle below is the input pixel stream, independently checked
 * against both banks, rather than another production conversion routine. */
enum hink_kw_waveform { HINK_LUT_WW, HINK_LUT_KW, HINK_LUT_WK, HINK_LUT_KK };

/* Independent register oracle from HINK-E0583A51 A0 (2023), printed
 * pp.24-25, "Under KW mode". Columns are {NEW, OLD}=00,01,10,11.
 * DDX bit1 chooses whether OLD participates; bit0 selects data polarity.
 * A successful SPI/BUSY transaction alone cannot detect a no-change LUT. */
static enum hink_kw_waveform hink_kw_select_lut(uint8_t cdi, bool old_bit, bool new_bit)
{
    static const enum hink_kw_waveform table[4][4] = {
        {HINK_LUT_WW, HINK_LUT_KW, HINK_LUT_WK, HINK_LUT_KK},
        {HINK_LUT_KK, HINK_LUT_WK, HINK_LUT_KW, HINK_LUT_WW},
        {HINK_LUT_KW, HINK_LUT_KW, HINK_LUT_WK, HINK_LUT_WK},
        {HINK_LUT_WK, HINK_LUT_WK, HINK_LUT_KW, HINK_LUT_KW}
    };
    return table[cdi & 3u][(new_bit ? 2u : 0u) | (old_bit ? 1u : 0u)];
}

static bool hink_kw_frame_crosses_to_target(uint8_t cdi, const uint8_t *old_bank,
                                          const uint8_t *new_bank,
                                          const uint8_t *target, size_t bytes)
{
    for (size_t i = 0; i < bytes; ++i) {
        for (uint8_t mask = 0x80; mask; mask >>= 1) {
            const enum hink_kw_waveform expected = (target[i] & mask) ? HINK_LUT_KW : HINK_LUT_WK;
            if (hink_kw_select_lut(cdi, (old_bank[i] & mask) != 0,
                                  (new_bank[i] & mask) != 0) != expected)
                return false;
        }
    }
    return true;
}

static void assert_hink_kw_frame_semantics(const uint8_t *wire, const uint8_t *target, size_t bytes)
{
    /* The truth table applies to KW/OTP mode, not to the tri-color mode. */
    assert((first_data_by_cmd[0x00][0] & 0x30u) == 0x10u);
    const uint8_t cdi = first_data_by_cmd[0x50][0];
    assert(hink_kw_frame_crosses_to_target(cdi, wire, wire + bytes, target, bytes));
    /* Regression witness: the old 0x21 setting selected only KK/WW when
     * both banks were identical, although BUSY and all byte counts passed. */
    assert(!hink_kw_frame_crosses_to_target(0x21, wire, wire + bytes, target, bytes));
}

static void test_hink_gray16(bool calibrated, bool lift, bool portrait)
{
    esp_err_t (*trial)(const uint8_t *,size_t,unsigned)=portrait?epd_hink_portrait_photo:
        lift?epd_hink_gray_lift_trial:calibrated?epd_hink_gray16_trial_v2:epd_hink_gray16_trial;
    const size_t pb=38880, pixels=648*480;
    uint8_t *photo=malloc(pixels/2),*wire=malloc(16*pb);assert(photo && wire);
    for(size_t i=0;i<pixels/2;i++)photo[i]=(uint8_t)(i*41+i/324);
    for(int pic=0;pic<2;pic++){
        const bool production_photo = calibrated && pic && (!lift || portrait);
        const int clean_passes = production_photo ? 2 : 0;
        reset_fake(61); wire_capture=wire; wire_capacity=16*pb;
        if(production_photo){
            fb_t fb={.width=648,.height=480,.photo_gray16=photo,.gray61_photo_version=portrait?3:2};
            assert(epd_display_from_buffer_mode(&fb,portrait ? EPD_REFRESH_FULL : EPD_REFRESH_FAST)==ESP_OK);
        }else assert(trial(pic?photo:NULL,pic?pixels/2:0,current_epoch)==ESP_OK);
        assert(wire_length==(6+clean_passes)*2*pb && refreshes==6+clean_passes && complete_count==1 && !mutex_depth && !alloc_count && !s_panel_seq_done);
        if(production_photo){
            for(size_t i=0;i<2*pb;i++)assert(wire[i]==0x00 && wire[2*pb+i]==0xff);
        }
        assert(first_data_count[0x00]==2+clean_passes && first_data_by_cmd[0x00][1+clean_passes]==0x3f);
        assert(first_data_count[0x50]==4+2*clean_passes && first_data_by_cmd[0x50][2+2*clean_passes]==0x21);
        for(int i=0;i<=clean_passes;i++){
            assert(first_data_by_cmd[0x00][i]==0x1f && first_data_by_cmd[0x50][2*i]==0x23);
        }
        assert(command_trace[command_count-1]==0x07 && first_data_by_cmd[0x07][0]==0xa5);
        assert(!data_bytes_by_cmd[0x01] && !data_bytes_by_cmd[0x82]);
        assert(data_bytes_by_cmd[0x30]==(calibrated?1:0));
        if(calibrated){
            int refreshed=0;
            for(size_t j=0;j<command_count;j++){
                if(command_trace[j]==0x12)refreshed++;
                if(command_trace[j]==0x30)assert(refreshed==1+clean_passes && first_data_by_cmd[0x30][0]==0x0f);
            }
        }
        unsigned exposures[5][4]={0};
        const unsigned bank_for_pair[]={4,2,3,1};
        for(unsigned bank=0;bank<6;bank++){
            unsigned len=(bank==1||bank==5)?42:60;assert(data_bytes_by_cmd[0x20+bank]==5*len);
            for(unsigned pass=0;pass<5;pass++){
                const uint8_t *lut=hink_gray_luts[pass][bank];
                assert(lut[4]==1 && lut[5]==1);
                for(unsigned k=6;k<len;k++)assert(!lut[k]);
                if(bank==0||bank==1||bank==5)assert(!lut[0]);
                for(unsigned pair=0;pair<4;pair++)if(bank==bank_for_pair[pair]){
                    for(unsigned k=0;k<4;k++){
                        unsigned level=(lut[0]>>(6-2*k))&3;assert(level==0 || level==(lift?2u:1u));
                        if(level)exposures[pass][pair]+=lut[1+k];
                    }
                }
            }
        }
        const unsigned original[]={0,1,2,3,4,5,6,7,8,10,12,14,16,19,22,0};
        const unsigned calibrated_targets[]={0,2,4,5,6,7,8,9,10,12,13,15,17,20,24,0};
        const unsigned lift_targets[]={0,1,2,3,4,5,6,7,8,9,10,12,14,17,21,0};
        const unsigned *targets=lift?lift_targets:calibrated?calibrated_targets:original;
        for(size_t i=0;i<pixels;i++){
            unsigned x=i%648,y=i/648,bit=7-i%8;
            unsigned s=pic?(photo[i/2]>>(i%2?0:4))&15:((y<240?x:647-x)*16)/648;
            static const unsigned matched[]={0,2,2,3,4,4,5,6,6,7,7,8,9,10,14,15};
            if(portrait)s=matched[s];
            unsigned total=0,hits=0;
            for(unsigned pass=0;pass<6;pass++){
                const uint8_t *old=wire+(clean_passes+pass)*2*pb;
                unsigned pair=2*((old[i/8]>>bit)&1)+((old[pb+i/8]>>bit)&1);
                if(!pass){assert(pair==((lift?s==15:s!=0)?3:0));continue;}
                unsigned length=exposures[pass-1][pair];hits+=length!=0;total+=length;
            }
            assert(total==targets[lift?s:15-s] && hits==(s!=0 && s!=15));
        }
        wire_capture=NULL;
        if(calibrated && pic){
            fb_t fb={.width=648,.height=480,.row_bytes=81,.plane_bytes=38880,.black=photo};
            int previous_resets=resets;
            assert(epd_display_from_buffer(&fb)==ESP_OK && refreshes==9+clean_passes && complete_count==2);
            assert(resets==previous_resets+3 && data_bytes_by_cmd[0x30]==1 && !s_panel_seq_done);
            for(unsigned i=0;i<3;i++){
                assert(first_data_by_cmd[0x00][2+clean_passes+i]==0x1f);
                assert(first_data_by_cmd[0x50][4+2*(clean_passes+i)]==0x23);
            }
        }
    }
    reset_fake(30);assert(trial(NULL,0,current_epoch)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(61);assert(trial(photo,60000,current_epoch)==ESP_ERR_INVALID_SIZE && !spi_calls);
    change_epoch_on_take=true;assert(trial(NULL,0,current_epoch)!=ESP_OK && !spi_calls);
    reset_fake(61);fail_alloc_at=1;assert(trial(NULL,0,current_epoch)==ESP_ERR_NO_MEM && !spi_calls);
    reset_fake(61);supersede_hink_gray_on_mask=true;
    assert(trial(NULL,0,current_epoch)==ESP_ERR_INVALID_STATE && refreshes==1 && !complete_count && !mutex_depth && !alloc_count);
    assert(command_trace[command_count-1]==0x07);
    reset_fake(61);missing_on_refresh=2;
    assert(trial(NULL,0,current_epoch)==ESP_ERR_TIMEOUT && refreshes==2 && !complete_count && !s_panel_seq_done);
    reset_fake(61);fail_spi_at=200;
    assert(trial(NULL,0,current_epoch)==SPI_FAULT && !complete_count && !mutex_depth && !alloc_count);
    if(calibrated && (!lift || portrait)){
        reset_fake(61);supersede_hink_on_sleep=true;
        assert(trial(photo,pixels/2,current_epoch)==ESP_ERR_INVALID_STATE);
        assert(refreshes==1 && !data_bytes_by_cmd[0x20] && !complete_count && !mutex_depth && !alloc_count);
        reset_fake(61);stuck_on_refresh=2;
        assert(trial(photo,pixels/2,current_epoch)==ESP_ERR_TIMEOUT);
        assert(refreshes==2 && !data_bytes_by_cmd[0x20] && !complete_count && !mutex_depth && !alloc_count);
    }
    free(photo);free(wire);
}

static void test_hink_grain_card(void)
{
    const size_t pb=38880;
    uint8_t *wire=malloc(14*pb);assert(wire);
    reset_fake(61);wire_capture=wire;wire_capacity=14*pb;
    assert(epd_hink_gray_grain_card(current_epoch)==ESP_OK && wire_length==14*pb);
    assert(refreshes==7 && complete_count==1 && !mutex_depth && !alloc_count && !s_panel_seq_done);
    assert(first_data_by_cmd[0x30][0]==0x0f && command_trace[command_count-1]==0x07);
    const int down[]={0,17,13,9,8,7,5,0},up[]={0,5,7,10,12,13,17,0};
    const unsigned bank_for_pair[]={4,2,3,1};
    for(size_t i=0;i<648u*480;i++){
        int col=(i%648)/81, lower=i>=648u*240;
        int dark_frames=0, light_frames=0;
        for(unsigned p=0;p<7;p++){
            const uint8_t *old=wire+p*2*pb;
            int shift=7-i%8;
            unsigned pair=2*((old[i/8]>>shift)&1)+((old[pb+i/8]>>shift)&1);
            if(!p){assert(pair==((lower?col==7:col!=0)?3:0));continue;}
            const uint8_t *lut=hink_gray_luts[p-1][bank_for_pair[pair]];
            assert(lut[5]==1);
            for(unsigned phase=0;phase<4;phase++){
                unsigned drive=(lut[0]>>(6-2*phase))&3;
                assert(drive!=3);
                if(drive==1)dark_frames+=lut[1+phase];
                if(drive==2)light_frames+=lut[1+phase];
            }
        }
        assert(dark_frames==(lower?0:down[col]) && light_frames==(lower?up[col]:0));
    }
    wire_capture=NULL;free(wire);
    reset_fake(26);assert(epd_hink_gray_grain_card(current_epoch)==ESP_ERR_NOT_SUPPORTED && !spi_calls);
    reset_fake(61);supersede_hink_gray_on_mask=true;
    assert(epd_hink_gray_grain_card(current_epoch)==ESP_ERR_INVALID_STATE && !complete_count && !alloc_count);
    reset_fake(61);missing_on_refresh=3;
    assert(epd_hink_gray_grain_card(current_epoch)==ESP_ERR_TIMEOUT && refreshes==3 && !s_panel_seq_done && !mutex_depth);
}

static void test_hink_e0583a51_reference(void)
{
    test_hink_gray16(false,false,false);
    test_hink_gray16(true,false,false);
    test_hink_gray16(true,true,false);
    test_hink_gray16(true,true,true);
    test_hink_grain_card();
    const epd_panel_t panel = EPD_PANEL_HINK_E0583A51_BW;
    const size_t pb = 38880, wire_bytes = 77760;
    uint8_t *bw = malloc(pb), *actual = malloc(3*wire_bytes);
    assert(bw && actual);
    for (size_t i = 0; i < pb; ++i)
        bw[i] = (uint8_t)(i * 37u + i / 81u);
    /* First/last pixels, adjacent bytes and row boundaries are asymmetric. */
    bw[0] = 0x7F; bw[1] = 0x80; bw[80] = 0xFE;
    bw[81] = 0x3F; bw[161] = 0xFC; bw[pb - 1] = 0x01;
    fb_t fb = {.width=648, .height=480, .row_bytes=81,
               .plane_bytes=38880, .black=bw};
    reset_fake(panel);
    assert(epd_width() == 648 && epd_height() == 480 && epd_plane_bytes() == 38880);
    assert(!epd_has_red() && !epd_has_yellow() && epd_panel_default_busy_idle(panel) == 1);
    assert(epd_refresh_capabilities() == EPD_REFRESH_CAP_FULL);
    epd_image_profile_t profile;
    assert(epd_panel_image_profile(panel, &profile));
    assert(!strcmp(profile.id, "mono-v1") && !strcmp(profile.color_type, "bw"));
    wire_capture = actual; wire_capacity = wire_bytes;
    refresh_duration_ms = 25000; /* A real full refresh must not hit the generic 12s limit. */
    assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_PARTIAL) == ESP_OK);
    assert(wire_length == wire_bytes);
    assert(!memcmp(actual, bw, pb) && !memcmp(actual + pb, bw, pb));
    assert_hink_kw_frame_semantics(actual, bw, pb);
    assert(data_bytes_by_cmd[0x10] == pb && data_bytes_by_cmd[0x13] == pb);
    assert(complete_count == 1 && refreshes == 1 && !alloc_count && !s_panel_seq_done);
    assert(now_ms >= 25000);
    const uint8_t commands[] = {0x00,0x61,0x50,0x04,0x10,0x13,0x12,0x02,0x07};
    assert(command_count == sizeof(commands));
    assert(!memcmp(command_trace, commands, sizeof(commands)));
    const uint8_t resolution[] = {0x02,0x88,0x01,0xE0};
    assert(first_data_count[0x00] == 1 && first_data_by_cmd[0x00][0] == 0x1F);
    assert(first_data_count[0x61] == 4 && !memcmp(first_data_by_cmd[0x61], resolution, 4));
    assert(first_data_count[0x50] == 2 && first_data_by_cmd[0x50][0] == 0x23 && first_data_by_cmd[0x50][1] == 0x07);
    assert(first_data_count[0x07] == 1 && first_data_by_cmd[0x07][0] == 0xA5);
    assert(reset_trace_count >= 3 && reset_levels[0] == 1 && reset_levels[1] == 0 && reset_levels[2] == 1);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 2);
    const int transfers = spi_calls, first_resets = resets;
    /* Sleeping after refresh requires a new reset before the next frame. */
    wire_length = 0;
    wire_capacity = 3*wire_bytes;
    assert(epd_display_from_buffer(&fb) == ESP_OK && resets > first_resets);
    assert(wire_length==3*wire_bytes && refreshes==4);
    for(size_t i=0;i<wire_bytes;i++)assert(actual[i]==0 && actual[wire_bytes+i]==255);
    assert_hink_kw_frame_semantics(actual+2*wire_bytes, bw, pb);
    assert(!s_panel_seq_done && !alloc_count && complete_count == 2);

    for (int black = 0; black <= 1; ++black) {
        const uint8_t expected = black ? 0 : 0xFF;
        memset(bw, expected, pb);
        reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
        assert(epd_display_from_buffer_mode(&fb, EPD_REFRESH_FAST) == ESP_OK);
        assert(wire_length == wire_bytes && refreshes == 1 && !s_panel_seq_done);
        for (size_t i = 0; i < wire_bytes; ++i) assert(actual[i] == expected);
        assert_hink_kw_frame_semantics(actual, bw, pb);
        reset_fake(panel); wire_capture = actual; wire_capacity = wire_bytes;
        assert(panel_fill_bw_red(expected, (uint8_t)~expected, (int)pb) == ESP_OK);
        assert(wire_length == wire_bytes && !alloc_count);
        for (size_t i = 0; i < wire_bytes; ++i) assert(actual[i] == expected);
        assert_hink_kw_frame_semantics(actual, bw, pb);
    }

    for (size_t i = 0; i < pb; ++i) bw[i] = (uint8_t)(i * 29u + i / 81u);
    const char *path = "epd-hink-e0583a51.raw";
    FILE *file = fopen(path, "wb"); assert(file);
    assert(fwrite(bw, 1, pb, file) == pb && !fclose(file));
    reset_fake(panel); wire_capture = actual; wire_capacity = 3*wire_bytes;
    assert(epd_display_from_file(path) == ESP_OK);
    assert(wire_length==3*wire_bytes && refreshes==3);
    for(size_t i=0;i<wire_bytes;i++)assert(actual[i]==0 && actual[wire_bytes+i]==255);
    assert_hink_kw_frame_semantics(actual+2*wire_bytes,bw,pb);
    assert(!alloc_count && !s_panel_seq_done && complete_count == 1);
    reset_fake(panel);supersede_hink_on_sleep=true;
    assert(epd_display_from_file_mode_epoch(path,EPD_REFRESH_FULL,current_epoch)==ESP_ERR_INVALID_STATE);
    assert(refreshes==1 && !complete_count && !mutex_depth && !alloc_count);
    assert(!remove(path));
    reset_fake(panel);wire_capture=actual;wire_capacity=2*wire_bytes;
    assert(epd_clear_screen_epoch(current_epoch)==ESP_OK && refreshes==2 && wire_length==2*wire_bytes);
    for(size_t i=0;i<wire_bytes;i++)assert(actual[i]==0 && actual[wire_bytes+i]==255);
    reset_fake(panel);stuck_on_refresh=2;
    assert_failed(epd_display_from_buffer(&fb),ESP_ERR_TIMEOUT);
    assert(refreshes==2 && !alloc_count);

    /* Every transfer in the init, both banks, refresh and sleep must propagate
     * failures without a success callback, a leak, or further hardware writes. */
    for (int fault = 1; fault <= transfers; ++fault) {
        reset_fake(panel); fail_spi_at = fault;
        assert_failed(epd_display_from_buffer(&fb), SPI_FAULT);
        assert(!alloc_count);
    }
    reset_fake(panel); fail_gpio_at = 1;
    assert_failed(epd_display_from_buffer(&fb), GPIO_FAULT);
    reset_fake(panel); fail_alloc_at = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_NO_MEM);
    assert(!alloc_count);
    reset_fake(panel); busy_mode = BUSY_STUCK;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!data_bytes_by_cmd[0x10] && !data_bytes_by_cmd[0x13]);
    reset_fake(panel); stuck_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(now_ms >= 60000 && !first_data_count[0x07] && !alloc_count);
    reset_fake(panel); missing_on_refresh = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07]);
    reset_fake(panel); stuck_on_poweroff = 1;
    assert_failed(epd_display_from_buffer(&fb), ESP_ERR_TIMEOUT);
    assert(!first_data_count[0x07]);

    reset_fake(panel); fb_t *cancelled = fb_create(); assert(cancelled);
    change_epoch_on_take = true;
    assert(epd_display_fb_free_mode_epoch(cancelled, EPD_REFRESH_FULL, current_epoch) == ESP_ERR_INVALID_STATE);
    assert(!alloc_count && !mutex_depth && !spi_calls && !gpio_calls && !complete_count);
    reset_fake(panel); fb_t wrong = fb; wrong.width = 600;
    assert(epd_display_from_buffer(&wrong) == ESP_ERR_INVALID_SIZE);
    assert(!spi_calls && !gpio_calls && !alloc_count && !complete_count);

    /* The web save is next-boot configuration. It neither replaces the active
     * driver during refresh nor rewrites a user's explicit BUSY selection. */
    reset_fake(EPD_PANEL_42_BWR);
    assert(epd_stage_panel_config_with_driver(panel, 1, NULL) == ESP_OK);
    assert(s_panel == EPD_PANEL_42_BWR && saved_record.panel == panel);
    assert(!spi_calls && !gpio_calls);
    epd_load_panel_from_nvs();
    assert(s_panel == panel && epd_busy_idle_level() == 1);
    assert(epd_init() == ESP_OK && !refreshes && !data_bytes_by_cmd[0x10]);
    for (int idle = 0; idle <= 1; ++idle) {
        reset_fake(panel); saved_panel = panel; saved_idle = idle;
        epd_load_panel_from_nvs();
        assert(s_panel == panel && epd_busy_idle_level() == idle && !nvs_writes);
    }
    reset_fake(panel); fake_tick_ms = 10; partial_tick_wakeup = true;
    assert(epd_display_from_buffer(&fb) == ESP_OK && !alloc_count);
    assert(reset_times[1] - reset_times[0] >= 200 && reset_times[2] - reset_times[1] >= 2);
    assert(rtos_block_calls && max_rom_since_block_us <= 22000);
    free(actual); free(bw);
    puts("ID61 HINK-E0583A51: 648x480 both BW banks, DDX crossing-LUT oracle rejects 0x21, memory/file/fill parity, endpoints, full fallback, sleep/wake, faults and saved configuration passed");
}
