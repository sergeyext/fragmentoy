vec2 mainSound(int samp, float time)
{
    return vec2(float(samp) / 16384.0, time * 4.0);
}
