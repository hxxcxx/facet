cmake_minimum_required (VERSION 3.24)

project (facet VERSION 0.1.0 LANGUAGES CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- 本机依赖路径（可被 cmake 命令行覆盖） ----
set (FACET_OCCT_ROOT     "F:/dev/occ8.0.1/opencascade"     CACHE PATH "OCCT 8.0.1 安装根（含 inc/ win64/）")
set (FACET_OCCT_3RDPARTY "F:/dev/occ8.0.1/3rdparty-vc14-64" CACHE PATH "OCCT 第三方依赖根")
set (FACET_QT_ROOT       "F:/dev/qt6/6.8.3/msvc2022_64"    CACHE PATH "Qt6 (msvc2022_64)")

if (NOT EXISTS "${FACET_OCCT_ROOT}/inc/Standard_Handle.hxx")
  message (FATAL_ERROR "OCCT 路径无效: ${FACET_OCCT_ROOT}（期望包含 inc/ 与 win64/）")
endif()
if (NOT EXISTS "${FACET_OCCT_ROOT}/win64/vc14/lib/TKernel.lib")
  message (FATAL_ERROR "OCCT 库目录无效: ${FACET_OCCT_ROOT}/win64/vc14")
endif()
if (NOT EXISTS "${FACET_QT_ROOT}/bin/qmake.exe")
  message (FATAL_ERROR "Qt 路径无效: ${FACET_QT_ROOT}")
endif()

list (PREPEND CMAKE_PREFIX_PATH "${FACET_QT_ROOT}")
find_package (Qt6 6.5 REQUIRED COMPONENTS Widgets)

# ---- OCCT 导入目标（自管导入；不使用 OCCT 自带 CMake 包） ----
# 注意：OCCT 的 Release/Debug 导入库同名、分目录存放（lib/libd、bin/bind），
# Debug/Release 输出目录必须分离，运行时按配置拷贝对应目录的 DLL。
set (FACET_OCCT_LIB_REL "${FACET_OCCT_ROOT}/win64/vc14/lib")
set (FACET_OCCT_LIB_DBG "${FACET_OCCT_ROOT}/win64/vc14/libd")
set (FACET_OCCT_BIN_REL "${FACET_OCCT_ROOT}/win64/vc14/bin")
set (FACET_OCCT_BIN_DBG "${FACET_OCCT_ROOT}/win64/vc14/bind")

# core（文档层）所需；app（显示层）在其上追加
set (FACET_OCCT_CORE_LIBS TKernel TKMath TKG2d TKG3d TKGeomBase TKBRep TKTopAlgo TKPrim TKXSBase TKDESTEP TKCDF TKLCAF TKXCAF)
set (FACET_OCCT_APP_LIBS  TKService TKV3d TKOpenGl TKVCAF TKMesh)
set (FACET_OCCT_LIBS ${FACET_OCCT_CORE_LIBS} ${FACET_OCCT_APP_LIBS})

foreach (_lib ${FACET_OCCT_LIBS})
  add_library (OCCT::${_lib} SHARED IMPORTED)
  set_target_properties (OCCT::${_lib} PROPERTIES
    IMPORTED_IMPLIB_RELEASE   "${FACET_OCCT_LIB_REL}/${_lib}.lib"
    IMPORTED_LOCATION_RELEASE "${FACET_OCCT_BIN_REL}/${_lib}.dll"
    IMPORTED_IMPLIB_DEBUG     "${FACET_OCCT_LIB_DBG}/${_lib}.lib"
    IMPORTED_LOCATION_DEBUG   "${FACET_OCCT_BIN_DBG}/${_lib}.dll"
    MAP_IMPORTED_CONFIG_MINSIZEREL     Release
    MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release)
  target_include_directories (OCCT::${_lib} INTERFACE "${FACET_OCCT_ROOT}/inc")
endforeach()

# MSVC：/utf-8 保证源码（含中文注释/字符串）编码一致
add_compile_options (
  $<$<CXX_COMPILER_ID:MSVC>:/utf-8>
  $<$<CXX_COMPILER_ID:MSVC>:/W3>)

# Debug/Release 输出分离，避免同名 DLL 互相覆盖
set (CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_BINARY_DIR}/bin/Debug")
set (CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin/Release")

enable_testing()

add_subdirectory (core)
add_subdirectory (app)
add_subdirectory (tests)
