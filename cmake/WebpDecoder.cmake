# Keep the scalar decoder in the existing codecs archive for offline SDK consumers.
set(_webp "${PROJECT_SOURCE_DIR}/third_party/libwebp")
set(_webp_config "${CMAKE_CURRENT_BINARY_DIR}/generated/webp")
file(CONFIGURE OUTPUT "${_webp_config}/src/webp/config.h" CONTENT "/* Portable scalar WebP decoder. */\n")
set(_webp_sources
    dec/alpha_dec.c dec/buffer_dec.c dec/frame_dec.c dec/idec_dec.c dec/io_dec.c
    dec/quant_dec.c dec/tree_dec.c dec/vp8_dec.c dec/vp8l_dec.c dec/webp_dec.c
    dsp/alpha_processing.c dsp/cpu.c dsp/dec.c dsp/dec_clip_tables.c dsp/filters.c
    dsp/lossless.c dsp/rescaler.c dsp/upsampling.c dsp/yuv.c
    utils/bit_reader_utils.c utils/color_cache_utils.c utils/filters_utils.c
    utils/huffman_utils.c utils/palette.c utils/quant_levels_dec_utils.c
    utils/random_utils.c utils/rescaler_utils.c utils/thread_utils.c utils/utils.c)
list(TRANSFORM _webp_sources PREPEND "${_webp}/src/")
target_sources(minvex_asset_codecs PRIVATE ${_webp_sources})
set_source_files_properties(${_webp_sources} PROPERTIES COMPILE_DEFINITIONS HAVE_CONFIG_H)
target_include_directories(minvex_asset_codecs SYSTEM PRIVATE "${_webp}" "${_webp_config}")
