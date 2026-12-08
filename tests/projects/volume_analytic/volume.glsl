void mainVolume(out vec4 color, in vec3 coord)
{
    float value = all(equal(iResolution, vec3(128.0))) &&
        all(equal(iChannelResolution[0], vec3(2.0))) &&
        abs(texelFetch(iChannel0, ivec3(1, 0, 1), 0).r - 128.0 / 255.0) < 0.00001 ? analyticVolume(coord) : -100.0;
    color = vec4(value, 0.25, 0.5, 0.75);
}
