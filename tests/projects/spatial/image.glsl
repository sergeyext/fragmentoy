void mainImage(out vec4 color, in vec2 fragCoord)
{
    color = vec4(fragCoord / iResolution.xy, iResolution.x / 32.0 + iResolution.y / 256.0, 1.0);
}
