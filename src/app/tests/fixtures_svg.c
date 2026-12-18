#include "../definc.h"
//

#include "fixtures_svg.h"
#include "fixtures.h"

#include <string.h>

#include "../util.h"

/* The fixture's geometry: the writer and the assertions read it from here. */
static const int g_svg_w = 100, g_svg_h = 100;
static const int g_rect_x = 10, g_rect_y = 10, g_rect_w = 60, g_rect_h = 40;
static const int g_circ_x = 80, g_circ_y = 80, g_circ_r = 15;

void fixture_svg_shape(int* w, int* h,
                       int* rx, int* ry, int* rw, int* rh,
                       int* ccx, int* ccy, int* cr)
{
    if (w)  *w  = g_svg_w;
    if (h)  *h  = g_svg_h;
    if (rx) *rx = g_rect_x;
    if (ry) *ry = g_rect_y;
    if (rw) *rw = g_rect_w;
    if (rh) *rh = g_rect_h;
    if (ccx)*ccx = g_circ_x;
    if (ccy)*ccy = g_circ_y;
    if (cr) *cr = g_circ_r;
}

static bool write_text(const char* name, const char* text)
{
    return fixture_write_raw(name, text, strlen(text));
}

bool fixture_write_svg_shapes(const char* name)
{
    char* body = heap_format("<svg xmlns=\"http://www.w3.org/2000/svg\" "
                             "width=\"%d\" height=\"%d\">"
                             "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"#ff0000\"/>"
                             "<circle cx=\"%d\" cy=\"%d\" r=\"%d\" fill=\"#0000ff\"/>"
                             "</svg>\n",
                             g_svg_w, g_svg_h,
                             g_rect_x, g_rect_y, g_rect_w, g_rect_h,
                             g_circ_x, g_circ_y, g_circ_r);
    if (!body) return false;
    bool ok = write_text(name, body);
    free(body);
    return ok;
}

bool fixture_write_svg_viewbox(const char* name, int vbw, int vbh)
{
    if (vbw <= 0 || vbh <= 0) return false;
    char* body = heap_format("<svg xmlns=\"http://www.w3.org/2000/svg\" "
                             "viewBox=\"0 0 %d %d\">"
                             "<rect width=\"%d\" height=\"%d\" fill=\"#00aa00\"/>"
                             "</svg>\n", vbw, vbh, vbw, vbh);
    if (!body) return false;
    bool ok = write_text(name, body);
    free(body);
    return ok;
}

bool fixture_write_svg_open_tag(const char* name)
{
    return write_text(name,
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">"
        "<rect x=\"5\" y=\"5\" width=\"20\" height=\"20\" fill=\"#ff0000\"");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_shapes100_svg)
{
    fixture_write_svg_shapes("shapes100.svg");
}

DEFINE_REQUIRE_FIXTURE(require_fixture_viewbox64x32_svg)
{
    fixture_write_svg_viewbox("viewbox64x32.svg", 64, 32);
}

DEFINE_REQUIRE_FIXTURE(require_fixture_broken_svg)
{
    fixture_write_svg_open_tag("broken.svg");
}
