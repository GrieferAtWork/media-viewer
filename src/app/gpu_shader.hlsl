/* gpu_shader.hlsl - the media pane's shader: a triangle over the drawn rect,
   painting it with the visible part of the media texture and blending
   transparent texels into the media background (checker tiles when the
   background tiles). The viewport is the rect, so every pixel drawn is part of
   it; the rest of the pane holds the display colour, cleared before the draw.

   The same shader paints a refinement pass's own texture: with `area` on, every
   destination cell is the exact average of the texels it covers instead of a
   single sample. With `blend` off the media's alpha is written as it is, so the
   backdrop behind a carried-over cell is decided when the pane draws the cells,
   not when they were filled.

   Regenerated into gpu_shader_code.h with the shader compiler tool:
     tools\shader-embed\shader-embed.exe src\app\gpu_shader.hlsl src\app\gpu_shader_code.h
*/

Texture2D     MediaTex;
SamplerState  MediaSampler;

struct VsOut { float4 pos : SV_Position; };

cbuffer Uniforms : register(b0) {
    float4 bg_a;         /* media background and its checker partner */
    float4 bg_b;
    int    rect_x0;      /* the drawn rect's first pixel, in target pixels */
    int    rect_y0;
    int    tile;         /* checker tile in pixels, 0 = plain          */
    int    origin_x;     /* client coords of the target's first pixel  */
    int    origin_y;
    int    nearest;      /* the CPU's integer nearest indices          */
    int    src_w;        /* texels of the source the shader samples    */
    int    src_h;
    int    dst_x0;       /* grid cell the rect's first pixel comes from */
    int    dst_y0;
    int    grid_w;       /* the display grid, in cells                 */
    int    grid_h;
    int    area;         /* average each cell instead of sampling it   */
    int    blend;        /* write the media's own alpha instead of the backdrop blend */
    int    pad1;
    int    pad2;
};

VsOut VS(float2 corner : POSITION)
{
    VsOut o;
    /* corners (0,0), (0,2), (2,0) cover the viewport. */
    o.pos = float4(corner.x * 2.0f - 1.0f, corner.y * 2.0f - 1.0f, 0.0f, 1.0f);
    return o;
}

/* The exact average of the texels cell (gx, gy) of the display grid covers: the
   cell spans [gx*src/grid, (gx+1)*src/grid), so a texel counts for the part of
   the cell it lies in. Whole numbers until the division, like the CPU pass.
   A texture read in a loop is unrolled by the compiler, so the span is walked
   with a fixed count: a pass is only opened for grids whose cells stay within
   AREA_SPAN texels in each axis. Texels outside the cell weigh 0, so the fixed
   count costs nothing but the compares. */
static const int AREA_SPAN = 8;

float4 cell_average(int gx, int gy)
{
    int x0 = (gx * src_w) / grid_w;
    int y0 = (gy * src_h) / grid_h;

    float2 uv0 = float2(((float)x0 + 0.5f) / (float)src_w,
                        ((float)y0 + 0.5f) / (float)src_h);

    float lo_x = (float)gx * (float)src_w, hi_x = (float)(gx + 1) * (float)src_w;
    float lo_y = (float)gy * (float)src_h, hi_y = (float)(gy + 1) * (float)src_h;
    float4 acc = float4(0.0f, 0.0f, 0.0f, 0.0f);

    for (int dy = 0; dy < AREA_SPAN; ++dy) {
        int y = y0 + dy;
        float wy = min((float)(y + 1) * (float)grid_h, hi_y) - max((float)y * (float)grid_h, lo_y);
        if (wy <= 0.0f) continue;

        for (int dx = 0; dx < AREA_SPAN; ++dx) {
            int x = x0 + dx;
            float wx = min((float)(x + 1) * (float)grid_w, hi_x) - max((float)x * (float)grid_w, lo_x);
            if (wx <= 0.0f) continue;
            acc += (wx * wy) * MediaTex.Sample(MediaSampler, uv0, int2(dx, dy));
        }
    }

    acc /= (float)src_w * (float)src_h;
    acc = floor(acc * 255.0f + 0.5f) / 255.0f;   /* the CPU rounds the byte sum */
    return clamp(acc, 0.0f, 1.0f);
}

float4 PS(float4 v : SV_Position) : SV_Target
{
    /* SV_Position is the pixel centre in the target, which is the sample the
       CPU composite takes for that pixel too. */
    int gx = dst_x0 + (int)v.x - rect_x0;
    int gy = dst_y0 + (int)v.y - rect_y0;

    float4 c;
    if (area) {
        c = cell_average(gx, gy);
    } else {
        float2 uv = float2((float)gx / (float)grid_w, (float)gy / (float)grid_h);

        if (nearest) {
            /* The exact source texel the CPU nearest sampling picks: integer
               division, no float rounding at a texel border. */
            int sx = (2 * gx * src_w + src_w) / (2 * grid_w);
            int sy = (2 * gy * src_h + src_h) / (2 * grid_h);
            uv = float2(((float)sx + 0.5f) / (float)src_w,
                        ((float)sy + 0.5f) / (float)src_h);
        }

        c = MediaTex.Sample(MediaSampler, uv);
    }

    /* A refinement pass's texture holds the media's own texels: the backdrop is
       blended when the pane draws it, not when the cells are filled. */
    if (!blend || c.a >= 1.0f) return float4(c.rgb, c.a);

    float4 bg = bg_a;
    if (tile > 0) {
        int tx = (int)((v.x + (float)origin_x) / (float)tile);
        int ty = (int)((v.y + (float)origin_y) / (float)tile);
        bg = ((tx + ty) & 1) ? bg_b : bg_a;
    }
    return bg + (c - bg) * c.a;
}
