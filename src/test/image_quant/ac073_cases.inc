static void test_ac073_color(epd_panel_t selected)
{
    panel = selected;
    width = 64; height = 48; accent_red = accent_yellow = true;
    const uint8_t samples[][3] = {{16,19,24},{130,137,141},{240,240,240},
                                 {76,50,167},{243,212,210},{210,95,15}};
    uint8_t rgb[64*48*3];
    for (size_t n=0;n<sizeof(samples)/sizeof(samples[0]);++n) {
        for (int i=0;i<64*48;++i) memcpy(rgb+i*3,samples[n],3);
        planes_t expected=quantize(rgb,64,48,false);
        for (int input=0;input<2;++input) {
            planes_t actual=convert_png(rgb,false,input,false);
            same_planes(&actual,&expected);
            if(n<3) for(int y=0;y<48;++y)for(int x=0;x<64;++x) assert(pixel_color(&actual,64,x,y)<2);
            free_planes(&actual);
        }
        free_planes(&expected);
        expected=quantize(rgb,64,48,true);
        planes_t actual=convert_png(rgb,true,false,false);
        same_planes(&actual,&expected);
        free_planes(&actual);free_planes(&expected);
    }
    for(int k=0;k<7;++k) {
        for(int i=0;i<64*48;++i)memcpy(rgb+i*3,ac073_rgb[k],3);
        planes_t actual=convert_png(rgb,false,true,true);
        for(int y=0;y<48;++y)for(int x=0;x<64;++x)assert(pixel_color(&actual,64,x,y)==k);
        free_planes(&actual);
    }
    const uint8_t old[][3]={{196,36,28},{255,232,0},{20,80,185},{40,150,90},
                           {192,35,42},{242,197,35},{28,79,165},{34,120,65}};
    for(int k=0;k<8;++k) {
        for(int i=0;i<64*48;++i)memcpy(rgb+i*3,old[k],3);
        planes_t actual=convert_png(rgb,false,false,true);
        for(int y=0;y<48;++y)for(int x=0;x<64;++x)assert(pixel_color(&actual,64,x,y)==k%4+2);
        free_planes(&actual);
    }
    for(int y=0;y<48;++y)for(int x=0;x<64;++x) {
        uint8_t *p=rgb+(y*64+x)*3;
        if(y<8)memset(p,x*255/63,3);
        else if(y<16)memcpy(p,ac073_rgb[x%7],3);
        else {p[0]=(x*17+y*11)%256;p[1]=(x*7+y*23)%256;p[2]=(x*31+y*3)%256;}
    }
    planes_t p=quantize(rgb,64,48,false);
    assert(fingerprint(&p)==UINT64_C(0x962f7a48e27845ba));
    printf("ACeP panel %d FS parity fingerprint: %016llx\n",panel,(unsigned long long)fingerprint(&p));
    free_planes(&p);
    puts("PASS: AC073 seven inks, legacy six inks, neutral protection, PNG file/memory and low-memory fallback");
}
