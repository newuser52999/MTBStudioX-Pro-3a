# Configure the private worker only. Leave the sealed V280 sources byte-identical.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  function(mtb_set_private_worker)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/cli.cpp" source)
    string(REPLACE "hm=2.3 math=H3.1" "hm=2.5 aml=V10 math=H3.1" source "${source}")
    string(REPLACE "[--take N]" "[--take N] [--geometry FILE.obj --origin X,Y,Z]" source "${source}")
    string(REPLACE "fs::path source, weights;" "fs::path source, weights, geometry; mtb::world::Point origin{};" source "${source}")
    string(REPLACE "else if (key == \"--source\")" "else if (key == \"--origin\") {
      std::istringstream values(text(i));
      values.imbue(std::locale::classic());
      char a,b;
      require(bool(values >> origin.x >> a >> origin.y >> b >> origin.z) && a==',' && b==',' &&
              mtb::world::finite(origin) && (values >> std::ws).eof(), \"expected finite --origin X,Y,Z\");
    } else if (key == \"--geometry\") geometry = fs::absolute(argv[i]).lexically_normal();
    else if (key == \"--source\")" source "${source}")
    string(REPLACE "bool all = route" "require(!flags.count(\"--origin\") || !geometry.empty(), \"--origin requires --geometry\");
  require(geometry.empty() || (route == \"asset\" && category.empty() && model.empty() && source.empty() && !prompt.empty() && geometry.extension() == \".obj\" && disk::plain(geometry, false, false) && fs::file_size(geometry) <= (8u << 20)), \"invalid geometry input\");
  bool all = route" source "${source}")
    string(REPLACE "j.category = category;" "if (!geometry.empty()) {
          j.geometry = ac::inputs::load(geometry);
          std::get<ac::inputs::Obj>(j.geometry).origin = origin;
        }
        j.category = category;" source "${source}")
    if(NOT source MATCHES "j.geometry = ac::inputs::load" OR NOT source MATCHES "invalid geometry input" OR NOT source MATCHES "--geometry")
      message(FATAL_ERROR "Unexpected V280 command implementation")
    endif()
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/private_cli.cpp" CONTENT "@source@" @ONLY)
    set_property(TARGET mtb_generate PROPERTY SOURCES "${CMAKE_CURRENT_BINARY_DIR}/private_cli.cpp")
    if(NOT MSVC AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
      target_compile_options(mtb_master PRIVATE -O1)
    endif()
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
      target_compile_options(mtb_generate PRIVATE --param=ggc-min-expand=7 --param=ggc-min-heapsize=8192 -ftrack-macro-expansion=0 -fno-var-tracking)
    endif()
  endfunction()
  cmake_language(DEFER CALL mtb_set_private_worker)
endif()
