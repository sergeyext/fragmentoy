void mainVolume(out vec4 c, in vec3 p) {
    float opposite = texelFetch(iChannel0, ivec3(0, 0, 127-int(p.z)), 0).r;
    float earlier = texelFetch(iChannel1, ivec2(0), 0).r + texture(iChannel2, vec3(1,0,0)).r;
    c = vec4((opposite + earlier)/8.0 + (p.z < 64.0 ? 1.0/64.0 : 2.0/64.0));
}
