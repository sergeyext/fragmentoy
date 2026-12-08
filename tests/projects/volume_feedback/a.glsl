void mainImage(out vec4 c, in vec2 p) { c = vec4(texelFetch(iChannel0, ivec3(0), 0).r + 1.0/32.0); }
