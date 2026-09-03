# facet/tests — core 集成测试（控制台）
add_executable (facet_tests test_document.cpp)

target_link_libraries (facet_tests PRIVATE facet::core)

add_test (NAME facet_tests COMMAND facet_tests)
set_tests_properties (facet_tests PROPERTIES
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  ENVIRONMENT "CSF_PluginDefaults=${FACET_OCCT_ROOT}/src/StdResource;CSF_XCAFDefaults=${FACET_OCCT_ROOT}/src/StdResource")
