# Private MASTER integration hook. No changes to the live root or sealed source.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  if(NOT DEFINED MTB_H30_PACKAGE OR NOT IS_DIRECTORY "${MTB_H30_PACKAGE}/packages/hybrid_intelligence/h25")
    message(FATAL_ERROR "Set MTB_H30_PACKAGE to the verified H3.0 package root")
  endif()
  set(h30 "${MTB_H30_PACKAGE}/packages/hybrid_intelligence")
  add_subdirectory("${h30}/patch40" "${CMAKE_CURRENT_BINARY_DIR}/h30-maths/patch40")
  add_subdirectory("${h30}/h25" "${CMAKE_CURRENT_BINARY_DIR}/h30-maths/h25")
  # Shared creative headers are used by multiple native MASTER targets. Link
  # the SAME router for every consumer in this private build, avoiding ODR
  # differences, copies of the math implementation or unresolved references.
  # HM::AML_V10 supplies the router once through its target dependencies.
  add_compile_definitions(MTB_HM23_MESH)
  option(MTB_HM24_CREATIVE "R2 cinematic intersections and smooth unions" OFF)
  if(MTB_HM24_CREATIVE)
    add_compile_definitions(MTB_HM24_CREATIVE)
  endif()
  include("${CMAKE_CURRENT_SOURCE_DIR}/../../../../geometry.cmake")
endif()

