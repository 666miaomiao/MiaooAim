/* API/ownership simulation against the pinned Espressif headers, NOT a JPEG codec. */
#ifdef CONFIG_MIAOOAIM_JPEG_OFFICIAL
static struct {
    bool active;
    unsigned w, h;
    int error_stage, process_error_at, bad_capacity, bad_count, bad_output, bad_input;
    jpeg_error_t error;
    unsigned opens, closes, allocations, releases, processes, rom;
} jpeg_mock;
typedef struct { jpeg_dec_config_t config; unsigned w, h, y; } mock_jpeg_handle_t;

static void mock_jpeg_pixels(uint8_t *out, unsigned w, unsigned y, unsigned rows)
{
    const uint8_t colors[][3]={{0,0,0},{255,255,255},{196,36,28},{255,232,0},{20,80,185},{40,150,90}};
    for (unsigned dy=0; dy<rows; ++dy) for (unsigned x=0; x<w; ++x)
        memcpy(out+((size_t)dy*w+x)*3, colors[(x/7+(y+dy)/3)%6], 3);
}

JRESULT host_jd_prepare(JDEC *jd, UINT (*input)(JDEC *, BYTE *, UINT), void *pool, UINT size, void *device)
{
    (void)pool; (void)size;
    if (!jpeg_mock.active) return JDR_FMT1;
    jd->device=device; jd->width=jpeg_mock.w; jd->height=jpeg_mock.h;
    BYTE magic[4];
    return input(jd,magic,4)==4 ? JDR_OK : JDR_FMT1;
}
JRESULT host_jd_decomp(JDEC *jd, UINT (*output)(JDEC *, void *, JRECT *), BYTE scale)
{
    jpeg_mock.rom++;
    unsigned w=(jd->width+(1u<<scale)-1)>>scale, h=(jd->height+(1u<<scale)-1)>>scale;
    uint8_t *buffer=malloc((size_t)w*16*3); assert(buffer);
    for (unsigned y=0; y<h; y+=16) {
        unsigned rows=h-y; if(rows>16)rows=16;
        mock_jpeg_pixels(buffer,w,y,rows);
        JRECT rect={.left=0,.right=w-1,.top=y,.bottom=y+rows-1};
        assert(output(jd,buffer,&rect));
    }
    free(buffer); return JDR_OK;
}
jpeg_error_t jpeg_dec_open(jpeg_dec_config_t *cfg, jpeg_dec_handle_t *out)
{
    *out=NULL;
    if(jpeg_mock.error_stage==1)return jpeg_mock.error;
    mock_jpeg_handle_t *h=calloc(1,sizeof(*h));assert(h);
    h->config=*cfg; h->w=cfg->scale.width ? cfg->scale.width:jpeg_mock.w;
    h->h=cfg->scale.height ? cfg->scale.height:jpeg_mock.h;
    assert(cfg->output_type==JPEG_PIXEL_FORMAT_RGB888&&cfg->rotate==JPEG_ROTATE_0D);
    assert(!cfg->block_enable||(!cfg->scale.width&&!cfg->scale.height));
    *out=h;jpeg_mock.opens++;return JPEG_ERR_OK;
}
jpeg_error_t jpeg_dec_parse_header(jpeg_dec_handle_t handle, jpeg_dec_io_t *io, jpeg_dec_header_info_t *info)
{
    (void)handle;assert(io->inbuf&&io->inbuf_len>=4);
    if(jpeg_mock.error_stage==2)return jpeg_mock.error;
    info->width=jpeg_mock.w;info->height=jpeg_mock.h;return JPEG_ERR_OK;
}
jpeg_error_t jpeg_dec_get_outbuf_len(jpeg_dec_handle_t handle, int *length)
{
    mock_jpeg_handle_t *h=handle;
    *length=h->w*3*(h->config.block_enable?16:h->h)+jpeg_mock.bad_capacity;
    return JPEG_ERR_OK;
}
jpeg_error_t jpeg_dec_get_process_count(jpeg_dec_handle_t handle, int *count)
{
    mock_jpeg_handle_t *h=handle;
    *count=(h->config.block_enable?(h->h+15)/16:1)+jpeg_mock.bad_count;return JPEG_ERR_OK;
}
jpeg_error_t jpeg_dec_process(jpeg_dec_handle_t handle, jpeg_dec_io_t *io)
{
    mock_jpeg_handle_t *h=handle;jpeg_mock.processes++;
    if(jpeg_mock.process_error_at==(int)jpeg_mock.processes)return jpeg_mock.error;
    unsigned rows=h->config.block_enable?16:h->h;
    if(rows>h->h-h->y)rows=h->h-h->y;
    mock_jpeg_pixels(io->outbuf,h->w,h->y,rows);
    io->out_size=rows*h->w*3+jpeg_mock.bad_output;
    io->inbuf_remain=jpeg_mock.bad_input?io->inbuf_len+1:0;
    h->y+=rows;return JPEG_ERR_OK;
}
jpeg_error_t jpeg_dec_close(jpeg_dec_handle_t handle)
{assert(handle);free(handle);jpeg_mock.closes++;return JPEG_ERR_OK;}
void *jpeg_calloc_align(size_t bytes, int alignment)
{
    if(jpeg_mock.error_stage==3)return NULL;
    void *p=NULL;assert(posix_memalign(&p,(size_t)alignment,bytes)==0);
    memset(p,0,bytes);jpeg_mock.allocations++;return p;
}
void jpeg_free_align(void *p)
{assert(p);jpeg_mock.releases++;free(p);}

static void test_official_jpeg_adapter(epd_panel_t id)
{
    panel=id;width=32;height=24;accent_red=accent_yellow=true;
    const uint8_t fake_stream[]={255,216,255,192,1,2,255,217};
    for(int scenario=0;scenario<10;scenario++) {
        memset(&jpeg_mock,0,sizeof(jpeg_mock));jpeg_mock.active=true;jpeg_mock.w=32;jpeg_mock.h=24;
        if(scenario==1){jpeg_mock.w=64;jpeg_mock.h=48;}
        if(scenario==2){jpeg_mock.w=33;jpeg_mock.h=25;}
        if(scenario==3){jpeg_mock.error_stage=1;jpeg_mock.error=JPEG_ERR_NO_MEM;}
        if(scenario==4){jpeg_mock.error_stage=2;jpeg_mock.error=JPEG_ERR_BAD_DATA;}
        if(scenario==5)jpeg_mock.bad_capacity=1;
        if(scenario==6)jpeg_mock.bad_output=1;
        if(scenario==7)jpeg_mock.bad_input=1;
        if(scenario==8){jpeg_mock.process_error_at=2;jpeg_mock.error=JPEG_ERR_NO_MEM;}
        if(scenario==9){jpeg_mock.process_error_at=2;jpeg_mock.error=JPEG_ERR_NO_MORE_DATA;}
        image_prepared_t p={0};
        esp_err_t err=image_prepare_memory(fake_stream,sizeof(fake_stream),&p);
        bool fails=scenario==4||scenario==5||scenario==6||scenario==7||scenario==9;
        bool fallback=scenario==2||scenario==3||scenario==8;
        assert((err!=ESP_OK)==fails);
        assert(jpeg_mock.rom==(unsigned)fallback);
        assert(p.stats.fallback_count==(unsigned)fallback);
        assert(jpeg_mock.opens==jpeg_mock.closes&&jpeg_mock.allocations==jpeg_mock.releases);
        if(!fails){assert(p.fb&&p.fb->width==32&&p.fb->height==24);image_prepared_release(&p);}
        else assert(!p.fb);
    }
    jpeg_mock.active=false;
    puts("PASS: official JPEG adapter API simulation: block/scaled/RGB888, bounded metadata, one ROM fallback, cleanup (not silicon codec verification)");
}
#else
static void test_official_jpeg_adapter(epd_panel_t id) { (void)id; }
#endif
