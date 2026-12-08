void mainImage(out vec4 color, in vec2 coord)
{
    int test = int(coord.x);
    vec3 lo = vec3(0.5 / 128.0);
    bool ok = true;
    float shift = float(iFrame) * 0.25;
    if (test == 0) {
        vec4 value = texelFetch(iChannel0, ivec3(0), 0);
        ok = value == vec4(-2.0 + 3.5 / 128.0 + shift, 0.0, 0.0, 1.0);
    } else if (test == 1) {
        ok = texelFetch(iChannel0, ivec3(127), 0).r == -2.0 + 892.5 / 128.0 + shift;
    } else if (test == 2) {
        ok = texelFetch(iChannel0, ivec3(1, 13, 75), 0).r == -2.0 + 330.5 / 128.0 + shift;
    } else if (test == 3) {
        ok = all(equal(iChannelResolution[0], vec3(128))) && all(equal(iChannelResolution[3], vec3(128)));
    } else if (test == 4) {
        ok = texture(iChannel0, lo + vec3(1,0,0)).r == -2.0 + 3.5 / 128.0 + shift &&
             texture(iChannel0, lo + vec3(0,1,0)).r == -2.0 + 3.5 / 128.0 + shift &&
             texture(iChannel0, lo + vec3(0,0,1)).r == -2.0 + 3.5 / 128.0 + shift;
    } else if (test == 5) {
        ok = texture(iChannel1, lo + vec3(1,0,0)).r == -2.0 + 130.5 / 128.0 + shift &&
             texture(iChannel1, lo + vec3(0,1,0)).r == -2.0 + 257.5 / 128.0 + shift &&
             texture(iChannel1, lo + vec3(0,0,1)).r == -2.0 + 511.5 / 128.0 + shift;
    } else if (test == 6) {
        ok = abs(texture(iChannel2, vec3(1.0 / 128.0)).r - (-2.0 + 7.0 / 128.0 + shift)) < 0.00001;
    } else if (test == 7) {
        ok = abs(textureLod(iChannel3, vec3(1.0 / 128.0), 1.0).r - (-2.0 + 7.0 / 128.0 + shift)) < 0.00001;
    }
    color = vec4(ok ? 1.0 : 0.0, 0.0, 0.0, 1.0);
}
