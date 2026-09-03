# facet/app — Qt 应用（依赖 core + OCCT 显示栈 + Qt6 Widgets）
set (CMAKE_AUTOMOC ON)

add_executable (facet_app WIN32
  main.cpp
  MainWindow.h    MainWindow.cpp
  ViewWidget.h    ViewWidget.cpp
  ViewNativeFilter.h ViewNativeFilter.cpp
  OccScene.h      OccScene.cpp
  DocQtBridge.h   DocQtBridge.cpp)

target_link_libraries (facet_app PRIVATE
  facet::core
  Qt6::Widgets)

foreach (_lib ${FACET_OCCT_APP_LIBS})
  target_link_libraries (facet_app PRIVATE OCCT::${_lib})
endforeach()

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
