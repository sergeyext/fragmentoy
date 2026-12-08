float readValue(sampler2D source, vec2 coord)
{
    return texelFetch(source, ivec2(coord), 0).r;
}

float seed(vec2 coord)
{
    return (floor(coord.x) + 2.0 * floor(coord.y) + 1.0) / 256.0;
}
