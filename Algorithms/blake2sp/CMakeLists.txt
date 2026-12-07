add_library(blake2sp_${ALGORITHMS_LEVEL} OBJECT blake2sp.c)

target_include_directories(blake2sp_${ALGORITHMS_LEVEL} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
