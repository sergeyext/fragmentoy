vec2 mainSound(int sampleIndex, float time) {
    float expected = iFrame % 2 == 0 ? 0.25 : 0.5;
    float value = texelFetch(iChannel0, ivec3(127, 1, 127), 0).r;
    return vec2(value == expected ? 0.375 : -0.375);
}
