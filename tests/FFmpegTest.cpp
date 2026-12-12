extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libswscale/swscale.h>
}

int main()
{
    return avformat_version() != 0 && avcodec_version() != 0 && avutil_version() != 0 &&
                   swscale_version() != 0 && avcodec_find_decoder(AV_CODEC_ID_VP8) != nullptr &&
                   avcodec_find_decoder(AV_CODEC_ID_THEORA) != nullptr && av_find_input_format("matroska") != nullptr &&
                   av_find_input_format("ogg") != nullptr
               ? 0
               : 1;
}
