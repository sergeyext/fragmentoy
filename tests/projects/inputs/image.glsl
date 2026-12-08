void mainImage(out vec4 color, in vec2 fragCoord)
{
    int column = int(fragCoord.x);
    if (column == 0)
        color = vec4(iDate.y / 16.0, iDate.z / 32.0, iDate.w / 256.0, 1.0);
    else if (column == 1)
        color = vec4(iMouse.xy / 8.0, iMouse.z / 8.0, 1.0);
    else if (column == 2)
        color = vec4(texelFetch(iChannel0, ivec2(65, 0), 0).r,
                     texelFetch(iChannel0, ivec2(65, 1), 0).r,
                     texelFetch(iChannel0, ivec2(65, 2), 0).r, 1.0);
    else
        color = vec4(iFrameRate / 64.0, 0.0, 0.0, 1.0);
}
