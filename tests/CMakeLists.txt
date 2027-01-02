find_package(Qt6 6.4 REQUIRED COMPONENTS Core Test)

add_executable(test_gpuinfo
  test_gpuinfo.cpp
  ${CMAKE_SOURCE_DIR}/src/gpuinfo.cpp
)
target_include_directories(test_gpuinfo PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_gpuinfo PRIVATE Qt6::Core Qt6::Test)
if(WIN32)
  target_link_libraries(test_gpuinfo PRIVATE dxgi dxguid)
endif()
add_test(NAME gpuinfo COMMAND test_gpuinfo)

add_executable(test_mix_transition_order
  test_mix_transition_order.cpp
  ${CMAKE_SOURCE_DIR}/src/models/mixtransitionorder.cpp
)
target_include_directories(test_mix_transition_order PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_mix_transition_order PRIVATE Qt6::Core Qt6::Test Qt6::Widgets PkgConfig::mlt++)
add_test(NAME mix_transition_order COMMAND test_mix_transition_order)

add_executable(test_dataqueue
  test_dataqueue.cpp
)
target_include_directories(test_dataqueue PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_dataqueue PRIVATE Qt6::Core Qt6::Test)
add_test(NAME dataqueue COMMAND test_dataqueue)

add_executable(test_proxyencode
  test_proxyencode.cpp
  ${CMAKE_SOURCE_DIR}/src/proxyencode.cpp
)
target_include_directories(test_proxyencode PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_proxyencode PRIVATE Qt6::Core Qt6::Test)
add_test(NAME proxyencode COMMAND test_proxyencode)

add_executable(test_exportpresetdialog
  test_exportpresetdialog.cpp
  ${CMAKE_SOURCE_DIR}/src/dialogs/addencodepresetdialog.cpp
)
target_include_directories(test_exportpresetdialog PRIVATE ${CMAKE_SOURCE_DIR}/src/dialogs)
target_link_libraries(test_exportpresetdialog PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME exportpresetdialog COMMAND test_exportpresetdialog -platform offscreen)

add_executable(test_edittransactiondialog
  test_edittransactiondialog.cpp
  ${CMAKE_SOURCE_DIR}/src/api/transaction.cpp
  ${CMAKE_SOURCE_DIR}/src/dialogs/edittransactiondialog.cpp
)
target_include_directories(test_edittransactiondialog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/CuteLogger/include
)
target_link_libraries(test_edittransactiondialog PRIVATE
  Qt6::Widgets Qt6::Network Qt6::Test PkgConfig::mlt++ CuteLogger
)
add_test(NAME edittransactiondialog COMMAND test_edittransactiondialog -platform offscreen)

add_executable(test_exportpresetproperties
  test_exportpresetproperties.cpp
  ${CMAKE_SOURCE_DIR}/src/exportpreset.cpp
)
target_include_directories(test_exportpresetproperties PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_exportpresetproperties PRIVATE Qt6::Core Qt6::Xml Qt6::Test PkgConfig::mlt++)
add_test(NAME exportpresetproperties COMMAND test_exportpresetproperties)

add_executable(test_filteranimation
  test_filteranimation.cpp
  ${CMAKE_SOURCE_DIR}/src/api/filteranimation.cpp
)
target_include_directories(test_filteranimation PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_filteranimation PRIVATE Qt6::Core Qt6::Test PkgConfig::mlt++)
add_test(NAME filteranimation COMMAND test_filteranimation)

add_executable(test_addonqmlgenerator
  test_addonqmlgenerator.cpp
  ${CMAKE_SOURCE_DIR}/src/controllers/addonqmlgenerator.cpp
)
target_include_directories(test_addonqmlgenerator PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_addonqmlgenerator PRIVATE Qt6::Core Qt6::Test PkgConfig::mlt++)
add_test(NAME addonqmlgenerator COMMAND test_addonqmlgenerator)

add_executable(test_subtitles
  test_subtitles.cpp
  ${CMAKE_SOURCE_DIR}/src/models/subtitles.cpp
)
target_include_directories(test_subtitles PRIVATE ${CMAKE_SOURCE_DIR}/src/models)
target_link_libraries(test_subtitles PRIVATE Qt6::Core Qt6::Test)
add_test(NAME subtitles COMMAND test_subtitles)

add_executable(test_hwdecoder_settings
  test_hwdecoder_settings.cpp
  ${CMAKE_SOURCE_DIR}/src/settings.cpp
)
target_include_directories(test_hwdecoder_settings PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/CuteLogger/include
)
target_link_libraries(test_hwdecoder_settings PRIVATE
  Qt6::Core
  Qt6::Multimedia
  Qt6::Test
  Qt6::Widgets
  CuteLogger
  PkgConfig::mlt++
)
add_test(NAME hwdecoder_settings COMMAND test_hwdecoder_settings)

add_executable(test_mcpserver
  test_mcpserver.cpp
  ${CMAKE_SOURCE_DIR}/src/mcp/forumsearch.cpp
  ${CMAKE_SOURCE_DIR}/src/mcp/httpserver.cpp
  ${CMAKE_SOURCE_DIR}/src/mcp/mcpclient.cpp
  ${CMAKE_SOURCE_DIR}/src/mcp/mcpserver.cpp
  ${CMAKE_SOURCE_DIR}/src/mcp/shotcuttools.cpp
  ${CMAKE_SOURCE_DIR}/src/mcp/toolregistry.cpp
)
target_include_directories(test_mcpserver PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/CuteLogger/include
)
# Covers transport and auxiliary tools, not shared API edits or transaction rollback.
target_compile_definitions(test_mcpserver PRIVATE SHOTCUT_MCP_NO_DEFAULT_TOOLS=1)
target_link_libraries(test_mcpserver PRIVATE Qt6::Core Qt6::Network Qt6::Test CuteLogger)
add_test(NAME mcpserver COMMAND test_mcpserver)

add_executable(test_util
  test_util.cpp
  ${CMAKE_SOURCE_DIR}/src/util_resource.cpp
)
target_include_directories(test_util PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_util PRIVATE Qt6::Core Qt6::Widgets Qt6::Test PkgConfig::mlt++)
add_test(NAME util COMMAND test_util)

add_executable(test_proxymanager
  test_proxymanager.cpp
)
target_include_directories(test_proxymanager PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_proxymanager PRIVATE Qt6::Core Qt6::Test)
add_test(NAME proxymanager COMMAND test_proxymanager)

add_executable(test_simplekeyframeseasing
  test_simplekeyframeseasing.cpp
  ${CMAKE_SOURCE_DIR}/src/simplekeyframeeasing.cpp
)
target_include_directories(test_simplekeyframeseasing PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_simplekeyframeseasing PRIVATE Qt6::Core Qt6::Test PkgConfig::mlt++)
add_test(NAME simplekeyframeseasing COMMAND test_simplekeyframeseasing)
