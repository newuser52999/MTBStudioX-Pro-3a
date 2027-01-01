# Optional. The owning project's root build is intentionally left unchanged.
if(TARGET mtb_asset_core_v35)
  return()
endif()
add_library(mtb_asset_core_v35 INTERFACE)
target_compile_features(mtb_asset_core_v35 INTERFACE cxx_std_20)
target_include_directories(mtb_asset_core_v35 INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/../..")
