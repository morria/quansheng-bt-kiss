# Pure C, no ESP-IDF APIs: the same sources build under test/host.
idf_component_register(
    SRCS "kiss.c" "ring_buf.c" "chunker.c" "bridge.c" "acars.c" "nmea_build.c"
         "textcmd.c"
    INCLUDE_DIRS "include"
)
