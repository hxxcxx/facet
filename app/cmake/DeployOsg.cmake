# facet/app/cmake — OSG 运行时部署（post-build 以脚本方式调用）
# 参数：FROM_DIR（vcpkg 按配置的 bin 目录）TO_DIR（exe 目录）OSG_VER（插件目录版本后缀）
# 只拷 osg*.dll / OpenThreads*.dll / osgPlugins-x.y.z，不带工具 exe 与 PDB。

file (GLOB _dlls
  "${FROM_DIR}/osg*.dll"
  "${FROM_DIR}/OpenThreads*.dll")
if (NOT _dlls)
  message (FATAL_ERROR "facet: OSG 运行库目录为空：${FROM_DIR}")
endif()

file (COPY ${_dlls} DESTINATION "${TO_DIR}")

set (_plugins "${FROM_DIR}/osgPlugins-${OSG_VER}")
if (EXISTS "${_plugins}")
  file (COPY "${_plugins}" DESTINATION "${TO_DIR}")
else()
  message (WARNING "facet: 未找到 OSG 插件目录：${_plugins}")
endif()
