void mainVolume(out vec4 c, in vec3 p) {
    c = vec4(iFrame % 2 == 0 ? 0.25 : 0.5, 0.5, 0.5, 0.5);
}
