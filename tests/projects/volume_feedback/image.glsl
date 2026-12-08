void mainImage(out vec4 c, in vec2 p) {
    int index = int(p.x);
    float value = index == 0 ? texelFetch(iChannel0, ivec3(0,0,0), 0).r :
                  index == 1 ? texelFetch(iChannel0, ivec3(0,0,127), 0).r :
                  index == 2 ? texelFetch(iChannel1, ivec2(0), 0).r :
                  index == 3 ? texelFetch(iChannel2, ivec2(0), 0).r : texture(iChannel3, vec3(1,0,0)).r;
    c = vec4(value, 0, 0, 1);
}
