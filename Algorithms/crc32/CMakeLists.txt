add_library(crc32_${ALGORITHMS_LEVEL} OBJECT crc32/Crc32.cpp)

target_include_directories(crc32_${ALGORITHMS_LEVEL} PUBLIC crc32)
