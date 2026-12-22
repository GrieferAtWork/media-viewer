/* gpu_shader.hlsl - the media pane's shader: one full-screen triangle that
   paints the pane with the visible part of the media texture, blending
   transparent texels into the media background (checker tiles when the
   background tiles).

   Regenerated into gpu_shader_code.h with the shader compiler tool:
     tools\shader-embed\shader-embed.exe src\app\gpu_shader.hlsl src\app\gpu_shader_code.h
*/

Texture2D     MediaTex;
SamplerState  MediaSampler;

struct VsOut { float4 pos : SV_Position; };

cbuffer Uniforms : register(b0) {
    float2 tex_min;      /* texture fraction the pane shows          */
    float2 tex_max;
    float4 bg_a;         /* media background and its checker partner */
    float4 bg_b;
    int    tile;         /* checker tile in pixels, 0 = plain        */
    int    origin_x;
    int    origin_y;
    float  view_w;       /* pane size in pixels                      */
    float  view_h;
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
    float2 t  = float2(v.x / view_w, v.y / view_h);
    float2 uv = float2(tex_min.x + t.x * (tex_max.x - tex_min.x),
                       tex_min.y + t.y * (tex_max.y - tex_min.y));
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
