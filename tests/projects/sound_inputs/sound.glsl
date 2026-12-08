vec2 mainSound(int samp, float time)
{
    return vec2(texelFetch(iChannel0, ivec2(0), 0).r,
        texelFetch(iChannel1, ivec2(65, 0), 0).r * 0.5 + iMouse.x / iResolution.x);
}
