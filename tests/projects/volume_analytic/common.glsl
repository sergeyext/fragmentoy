float analyticVolume(vec3 p)
{
    return (p.x + 2.0 * p.y + 4.0 * p.z) / 128.0 - 2.0 + float(iFrame) * 0.25;
}
