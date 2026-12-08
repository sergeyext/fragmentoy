void mainImage(out vec4 color, in vec2 coord)
{
    color = vec4(readValue(iChannel0, coord), readValue(iChannel1, coord), readValue(iChannel2, coord), 1.0);
}
