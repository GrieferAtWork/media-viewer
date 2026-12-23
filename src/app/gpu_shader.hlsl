/* gpu_shader.hlsl - the media pane's shader: one full-screen triangle over the
   display area, painting the media rect with the visible part of the media
   texture and blending transparent texels into the media background (checker
   tiles when the background tiles). Outside the media rect the pane is the
   display colour.

   Regenerated into gpu_shader_code.h with the shader compiler tool:
     tools\shader-embed\shader-embed.exe src\app\gpu_shader.hlsl src\app\gpu_shader_code.h
*/

Texture2D     MediaTex;
SamplerState  MediaSampler;

struct VsOut { float4 pos : SV_Position; };

cbuffer Uniforms : register(b0) {
    float4 bg_a;         /* media background and its checker partner */
    float4 bg_b;
    float4 display;      /* the colour around the media rect           */
    int    rect_x0;      /* the media rect, in pane pixels             */
    int    rect_y0;
    int    rect_x1;
    int    rect_y1;
    int    tile;         /* checker tile in pixels, 0 = plain          */
    int    origin_x;     /* client coords of the pane's first pixel    */
    int    origin_y;
    int    nearest;      /* the CPU's integer nearest indices          */
    int    src_w;        /* texels of the source the pane samples      */
    int    src_h;
    int    dst_x0;       /* grid cell the media rect starts in         */
    int    dst_y0;
    int    grid_w;       /* the display grid, in cells                 */
    int    grid_h;
    int    pad0;
    int    pad1;
};

VsOut VS(float2 corner : POSITION)
{
    VsOut o;
    /* corners (0,0), (0,2), (2,0) cover the viewport. */
    o.pos = float4(corner.x * 2.0f - 1.0f, corner.y * 2.0f - 1.0f, 0.0f, 1.0f);
    return o;
}

float4 PS(float4 v : SV_Position) : SV_Target
{
    if (v.x < (float)rect_x0 || v.x >= (float)rect_x1 ||
        v.y < (float)rect_y0 || v.y >= (float)rect_y1)
        return display;

    /* SV_Position is the pixel centre, which is the sample the CPU composite
       takes for that pixel too. */
    int gx = dst_x0 + (int)v.x - rect_x0;
    int gy = dst_y0 + (int)v.y - rect_y0;
    float2 uv = float2((float)gx / (float)grid_w, (float)gy / (float)grid_h);

    if (nearest) {
        /* The exact source texel the CPU nearest sampling picks: integer
           division, no float rounding at a texel border. */
        int sx = (2 * gx * src_w + src_w) / (2 * grid_w);
        int sy = (2 * gy * src_h + src_h) / (2 * grid_h);
        uv = float2(((float)sx + 0.5f) / (float)src_w,
                    ((float)sy + 0.5f) / (float)src_h);
    }

    float4 c = MediaTex.Sample(MediaSampler, uv);
    if (c.a >= 1.0f) return float4(c.rgb, 1.0f);

    float4 bg = bg_a;
    if (tile > 0) {
        int tx = (int)((v.x + (float)origin_x) / (float)tile);
        int ty = (int)((v.y + (float)origin_y) / (float)tile);
        bg = ((tx + ty) & 1) ? bg_b : bg_a;
    }
    return bg + (c - bg) * c.a;
}
