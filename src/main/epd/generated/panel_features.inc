/* Generated capability helpers; no runtime table or ABI added. */
static inline bool epd_panel_uses_el073tf1_encoding(epd_panel_t panel)
{
    return panel == EPD_PANEL_EL073TF1_E6;
}

static inline bool epd_panel_has_full_color(epd_panel_t panel)
{
    return panel == EPD_PANEL_E6_37_6C ||
           panel == EPD_PANEL_E6_GDEH037E01_480X720 ||
           panel == EPD_PANEL_EL073TF1_E6 ||
           panel == EPD_PANEL_AC073TC1_7C ||
           panel == EPD_PANEL_AC057TC1_7C;
}

static inline bool epd_panel_has_seven_color(epd_panel_t panel)
{
    return panel == EPD_PANEL_AC073TC1_7C ||
           panel == EPD_PANEL_AC057TC1_7C;
}
