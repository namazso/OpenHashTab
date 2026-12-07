add_library(streebog_${ALGORITHMS_LEVEL} OBJECT streebog/gost3411-2012-core.c)

target_include_directories(streebog_${ALGORITHMS_LEVEL} PUBLIC streebog ${CMAKE_CURRENT_SOURCE_DIR})
