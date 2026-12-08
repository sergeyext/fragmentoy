void mainImage(out vec4 color, in vec2 fragCoord)
{
    color = vec4(float(iFrame) / 16.0, iTime, iTimeDelta, 1.0);
}
