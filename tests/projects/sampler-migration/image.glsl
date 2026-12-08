void mainImage(out vec4 color, in vec2 coord)
{
    int column = int(coord.x);
    int channel = column / 2;
    ivec2 texel = ivec2(channel < 2 ? column % 2 : 0, int(coord.y) % 2);
    if (channel == 0)
        color = texelFetch(iChannel0, texel, 0);
    else if (channel == 1)
        color = texelFetch(iChannel1, texel, 0);
    else if (channel == 2)
        color = texelFetch(iChannel2, texel, 0);
    else
        color = texelFetch(iChannel3, texel, 0);
}
