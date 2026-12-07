add_library(crc64_${ALGORITHMS_LEVEL} OBJECT crc64.cpp)

target_include_directories(crc64_${ALGORITHMS_LEVEL} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
