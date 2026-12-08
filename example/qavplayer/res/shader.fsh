#version 330 core
in  vec2 TexCord;
out vec4 FragColor;

uniform int       frameLayout = 0;   // 1=planar 2=semi-planar 3=packed
uniform int       range       = 1;   // 1=limited(16-235) 2=full(0-255)
uniform float     sampleScale = 1.0;

uniform sampler2D tex_y;
uniform sampler2D tex_u;
uniform sampler2D tex_v;
uniform sampler2D tex_uv;
uniform sampler2D tex_rgb;

void main()
{
    if (frameLayout == 3)
    {
        FragColor = vec4(texture(tex_rgb, TexCord).rgb, 1.0);
        return;
    }

    vec3 yuv;
    if (frameLayout == 1)
    {
        yuv = vec3(texture(tex_y, TexCord).r,
                   texture(tex_u, TexCord).r,
                   texture(tex_v, TexCord).r);
    }
    else if (frameLayout == 2)
    {
        vec2 uv = texture(tex_uv, TexCord).rg;
        yuv = vec3(texture(tex_y, TexCord).r, uv.x, uv.y);
    }
    else
    {
        FragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    yuv *= sampleScale;

    if (range == 1)
    {
        yuv.x = (yuv.x - 16.0 / 255.0) * (255.0 / 219.0);
        yuv.y = (yuv.y - 128.0 / 255.0) * (255.0 / 224.0);
        yuv.z = (yuv.z - 128.0 / 255.0) * (255.0 / 224.0);
    }
    else
    {
        yuv.y -= 0.5;
        yuv.z -= 0.5;
    }

    vec3 rgb = mat3(1.0, 1.0, 1.0,
                    0.0, -0.39465, 2.03211,
                    1.13983, -0.58060, 0.0) * yuv;
    FragColor = vec4(rgb, 1.0);
}
