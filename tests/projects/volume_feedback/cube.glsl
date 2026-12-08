void mainCubemap(out vec4 c, in vec2 p, in vec3 o, in vec3 d) {
    c = vec4(texelFetch(iChannel0, ivec2(0), 0).r + texelFetch(iChannel1, ivec3(0), 0).r);
}
