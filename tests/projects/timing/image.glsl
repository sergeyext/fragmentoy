void mainImage(out vec4 color, in vec2 coord)
{
    if (mod(floor(coord.x), 2.0) == 0.0)
        color = vec4(float(iFrame) / 16.0, iTime / 2.0, iTimeDelta * 4.0, 1.0);
    else
        color = vec4(iFrameRate / 64.0, iDate.y / 16.0, iDate.z / 32.0, 1.0);
}
