void mainImage(out vec4 color, in vec2 coord)
{
    color = vec4(readValue(iChannel0, coord) + readValue(iChannel1, coord) * 0.25 + seed(coord), 0.0, 0.0, 1.0);
}
