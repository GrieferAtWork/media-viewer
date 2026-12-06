#include "definc.h"
//

#include "settings.h"

/* --------------------------------------------------------------------------
   Defaults live here and nowhere else. The UI reads settings(); it never
   hard-codes a colour, a size or a font.
   -------------------------------------------------------------------------- */

static Settings g_settings;

const Settings* settings(void) { return &g_settings; }

void settings_reset(void)
{
    g_settings.display_bg[0] = 0x00; g_settings.display_bg[1] = 0x00; g_settings.display_bg[2] = 0x00;
    g_settings.bar_bg[0]     = 0x33; g_settings.bar_bg[1]     = 0x33; g_settings.bar_bg[2]     = 0x33;
    g_settings.text_fg[0]    = 0xFF; g_settings.text_fg[1]    = 0xFF; g_settings.text_fg[2]    = 0xFF;
    g_settings.media_bg[0]   = 0x00; g_settings.media_bg[1]   = 0x00; g_settings.media_bg[2]   = 0x00;

    g_settings.logical_w        = 800;
    g_settings.logical_h        = 600;
    g_settings.bar_height       = 40;   /* exactly button_h + 2 * bar_pad */
    g_settings.bar_pad          = 8;
    g_settings.button_w         = 90;
    g_settings.button_h         = 24;

    g_settings.font_size        = 20;
    g_settings.ui_font_size     = 14;

    g_settings.fullscreen_hides_bar = 1;
}

void settings_set_display_background(int r, int g, int b)
{
    g_settings.display_bg[0] = (unsigned char)r;
    g_settings.display_bg[1] = (unsigned char)g;
    g_settings.display_bg[2] = (unsigned char)b;
}

void settings_set_bar_background(int r, int g, int b)
{
    g_settings.bar_bg[0] = (unsigned char)r;
    g_settings.bar_bg[1] = (unsigned char)g;
    g_settings.bar_bg[2] = (unsigned char)b;
}

void settings_set_text_colour(int r, int g, int b)
{
    g_settings.text_fg[0] = (unsigned char)r;
    g_settings.text_fg[1] = (unsigned char)g;
    g_settings.text_fg[2] = (unsigned char)b;
}

void settings_set_media_background(int r, int g, int b)
{
    g_settings.media_bg[0] = (unsigned char)r;
    g_settings.media_bg[1] = (unsigned char)g;
    g_settings.media_bg[2] = (unsigned char)b;
}

void settings_set_client_size(int logical_w, int logical_h)
{
    if (logical_w <= 0 || logical_h <= 0) return;
    g_settings.logical_w = logical_w;
    g_settings.logical_h = logical_h;
}

/* The band must always be tall enough to hold a padded row of buttons. */
static void enforce_bar_height(void)
{
    int needed = g_settings.button_h + 2 * g_settings.bar_pad;
    if (g_settings.bar_height < needed) g_settings.bar_height = needed;
}

void settings_set_bar_height(int logical_px)
{
    if (logical_px <= 0) return;
    g_settings.bar_height = logical_px;
    enforce_bar_height();
}

void settings_set_bar_pad(int logical_px)
{
    if (logical_px < 0) return;
    g_settings.bar_pad = logical_px;
    enforce_bar_height();
}

void settings_set_button_size(int logical_w, int logical_h)
{
    if (logical_w <= 0 || logical_h <= 0) return;
    g_settings.button_w = logical_w;
    g_settings.button_h = logical_h;
    enforce_bar_height();
}

void settings_set_font_size(int logical_px)
{
    if (logical_px <= 0) return;
    g_settings.font_size = logical_px;
}

void settings_set_ui_font_size(int logical_px)
{
    if (logical_px <= 0) return;
    g_settings.ui_font_size = logical_px;
}

void settings_set_fullscreen_hides_bar(int on)
{
    g_settings.fullscreen_hides_bar = on ? 1 : 0;
}
