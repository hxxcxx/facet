# facet/app — Qt 应用（依赖 core + OCCT 显示栈 + Qt6 Widgets）
set (CMAKE_AUTOMOC ON)

add_executable (facet_app WIN32
  main.cpp
  MainWindow.h    MainWindow.cpp
  ViewWidget.h    ViewWidget.cpp
  ViewNativeFilter.h ViewNativeFilter.cpp
  OccScene.h      OccScene.cpp
  MultiSceneView.h MultiSceneView.cpp
  DocQtBridge.h   DocQtBridge.cpp
  SceneView.h)

target_link_libraries (facet_app PRIVATE
  facet::core
  Qt6::Widgets)

foreach (_lib ${FACET_OCCT_APP_LIBS})
  target_link_libraries (facet_app PRIVATE OCCT::${_lib})
endforeach()

# ---- 可选 OSG 双后端（未找到时自动跳过，主线不受影响）----
option (FACET_WITH_OSG "启用 OSG 双渲染后端" ON)
if (FACET_WITH_OSG)
  find_package (OpenSceneGraph QUIET COMPONENTS osgViewer osgDB osgUtil osgGA osg)
  if (OpenSceneGraph_FOUND)
    message (STATUS "facet: OSG 后端已启用 (${OpenSceneGraph_VERSION})")
    target_sources (facet_app PRIVATE
      OsgSceneView.h  OsgSceneView.cpp
      OsgViewWidget.h OsgViewWidget.cpp)
    target_compile_definitions (facet_app PRIVATE FACET_HAVE_OSG=1)
    target_include_directories (facet_app PRIVATE ${OPENSCENEGRAPH_INCLUDE_DIRS})
    target_link_libraries (facet_app PRIVATE ${OPENSCENEGRAPH_LIBRARIES})
    if (MSVC)
      # OSG 头要求 M_PI 等 POSIX 数学常量；wgl*（OsgViewWidget 的上下文让位）在 Opengl32
      target_compile_definitions (facet_app PRIVATE _USE_MATH_DEFINES)
      target_link_libraries (facet_app PRIVATE Opengl32)
    endif()

    # 运行时根：从 include 路径回推 vcpkg 的 installed/<triplet>
    list (GET OPENSCENEGRAPH_INCLUDE_DIRS 0 _facet_osg_inc)
    cmake_path (GET _facet_osg_inc PARENT_PATH _facet_osg_root)
    add_custom_command (TARGET facet_app POST_BUILD
      COMMAND "${CMAKE_COMMAND}"
        -DFROM_DIR="$<IF:$<CONFIG:Debug>,${_facet_osg_root}/debug/bin,${_facet_osg_root}/bin>"
        -DTO_DIR="$<TARGET_FILE_DIR:facet_app>"
        -DOSG_VER="${OpenSceneGraph_VERSION}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeployOsg.cmake"
      COMMENT "部署 OSG 运行库（osg*/OpenThreads/插件）")
  else()
    message (STATUS "facet: 未找到 OpenSceneGraph，OSG 后端未启用（vcpkg: F:/dev/vcpkg）")
  endif()
endif()

# ---- 运行时部署 ----
# 1) Qt：windeployqt（自动按构建配置选择 debug/release DLL）
add_custom_command (TARGET facet_app POST_BUILD
  COMMAND "${FACET_QT_ROOT}/bin/windeployqt.exe" --no-translations --no-opengl-sw "$<TARGET_FILE:facet_app>"
  COMMENT "部署 Qt 运行时")

# 2) OCCT：按配置整目录拷贝（bin=Release / bind=Debug，同名 DLL 必须分目录）
add_custom_command (TARGET facet_app POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_directory
    "$<IF:$<CONFIG:Debug>,${FACET_OCCT_BIN_DBG},${FACET_OCCT_BIN_REL}>"
    "$<TARGET_FILE_DIR:facet_app>"
  COMMENT "拷贝 OCCT 运行库")

# 4) OCCT 资源文件（Plugin / XCAF 格式定义，持久化必需；由 main.cpp 设置 CSF_* 指向）
file (COPY
  "${FACET_OCCT_ROOT}/src/StdResource/Plugin"
  "${FACET_OCCT_ROOT}/src/StdResource/XCAF"
  DESTINATION "${CMAKE_BINARY_DIR}/occt-resources")
add_custom_command (TARGET facet_app POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_BINARY_DIR}/occt-resources" "$<TARGET_FILE_DIR:facet_app>/occt-resources"
  COMMENT "部署 OCCT 资源文件")

# 3) OCCT 第三方依赖（freetype/freeimage/tbb/jemalloc/ffmpeg 等，版本号以目录通配适应）
file (GLOB _facet_tp_dirs
  "${FACET_OCCT_3RDPARTY}/freetype*"
  "${FACET_OCCT_3RDPARTY}/freeimage*"
  "${FACET_OCCT_3RDPARTY}/tbb*"
  "${FACET_OCCT_3RDPARTY}/jemalloc*"
  "${FACET_OCCT_3RDPARTY}/ffmpeg*"
  "${FACET_OCCT_3RDPARTY}/openvr*")
foreach (_dir ${_facet_tp_dirs})
  if (EXISTS "${_dir}/bin")
    add_custom_command (TARGET facet_app POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_dir}/bin" "$<TARGET_FILE_DIR:facet_app>"
      COMMENT "拷贝第三方运行库: ${_dir}")
  endif()
  # 个别依赖把 DLL 放在 bin/win64 子目录（如 openvr），需拷平
  if (EXISTS "${_dir}/bin/win64")
    add_custom_command (TARGET facet_app POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_dir}/bin/win64" "$<TARGET_FILE_DIR:facet_app>"
      COMMENT "拷贝第三方运行库: ${_dir}/bin/win64")
  endif()
endforeach()
