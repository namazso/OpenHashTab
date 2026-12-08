add_library(xxHash_${ALGORITHMS_LEVEL} OBJECT xxhash.c)

target_include_directories(xxHash_${ALGORITHMS_LEVEL} PUBLIC ${xxhash_SOURCE_DIR})
