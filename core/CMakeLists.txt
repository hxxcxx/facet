# facet/core — 文档层静态库（OCCT + STL，零 Qt 依赖）
add_library (facet_core STATIC
  src/Document.cpp
  src/CommandScope.cpp)

add_library (facet::core ALIAS facet_core)

target_include_directories (facet_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

foreach (_lib ${FACET_OCCT_CORE_LIBS})
  target_link_libraries (facet_core PUBLIC OCCT::${_lib})
endforeach()
