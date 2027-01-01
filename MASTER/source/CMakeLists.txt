cmake_minimum_required(VERSION 3.20)
project(MTB_H25_candidate LANGUAGES CXX)
enable_testing()
# This is the standalone package root, NOT the live MASTER root.
add_subdirectory(packages/hybrid_intelligence/patch40)
add_subdirectory(packages/hybrid_intelligence/h25)
add_subdirectory(packages/hybrid_intelligence/h26)
add_subdirectory(packages/hybrid_intelligence/h27)
include(hm_aml.cmake)
add_subdirectory(packages/hybrid_intelligence/h30)
add_subdirectory(packages/hybrid_intelligence/h31)

