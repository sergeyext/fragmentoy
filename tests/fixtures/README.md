The two 32 x 32 VP8 test videos are generated from FFmpeg's `testsrc2`
filter at 2 fps for two seconds. They exercise BT.709 limited and full color
range; the limited-range file has a five-second stream start offset.

Generation uses FFmpeg's `testsrc2`, `setpts=PTS+5/TB`, `libvpx` with
`-deadline best`, `-colorspace bt709`, and respectively `-color_range tv`
or `-color_range pc`; the offset file also uses `-copyts`.
