void mainImage(out vec4 color, in vec2 coord)
{
    int column = int(coord.x);
    int channel = column / 2;
    vec2 uv = vec2((column % 2 == 0) ? 0.25 : 1.25, (int(coord.y) % 2 == 0) ? 0.25 : 0.75);
    if (channel == 0)
        color = texture(iChannel0, uv);
    else if (channel == 1)
        color = texture(iChannel1, uv);
    else if (channel == 2)
        color = texture(iChannel2, uv);
    else
        color = texture(iChannel3, uv);
}
