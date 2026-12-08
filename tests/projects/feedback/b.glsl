void mainImage(out vec4 color, in vec2 coord)
{
    color = vec4(readValue(iChannel0, coord) + readValue(iChannel1, coord) * 0.25 + 1.0 / 256.0, 0.0, 0.0, 1.0);
}
