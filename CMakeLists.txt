cmake_minimum_required(VERSION 3.12...3.31)

if (${CMAKE_VERSION} VERSION_GREATER_EQUAL "3.20")
  cmake_policy(SET CMP0115 NEW)
endif()

if(NOT DEFINED SHOTCUT_VERSION)
  string(TIMESTAMP SHOTCUT_VERSION "%y.%m.%d")
  # Remove leading zeros from each digit group
  string(REGEX REPLACE "0*([0-9]+)" "\\1" SHOTCUT_VERSION "${SHOTCUT_VERSION}")
endif()

project(shotcut
  VERSION ${SHOTCUT_VERSION}
  DESCRIPTION "cross-platform (Qt), open-source (GPLv3) video editor"
  HOMEPAGE_URL "https://www.shotcut.org"
  LANGUAGES C CXX
)

if(WIN32)
  option(WINDOWS_DEPLOY "Install exes/libs directly to prefix (no subdir /bin)" ON)
endif()
option(CLANG_FORMAT "Enable Clang Format" ON)
option(BUILD_DOCS "Build QDoc API documentation" OFF)
option(EXTERNAL_LAUNCHERS "Whether include features to launch external programs; for example, this should be off for Flatpak due to sandbox." ON)
option(USE_VULKAN_DECODE "Whether to use Vulkan for hardware video decoding" ON)
if (UNIX AND NOT APPLE)
  option(BUILD_MINIMAL_MEDIA_BACKEND "Whether to build the `minimal` Qt media backend for Linux/BSD" OFF)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(FeatureSummary)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

find_package(Qt6 6.4 REQUIRED
  COMPONENTS
  Charts
  Multimedia
  Network
  OpenGL
  OpenGLWidgets
  QuickControls2
  QuickWidgets
  Sql
  WebSockets
  Widgets
  Xml
)
if(Qt6_VERSION VERSION_GREATER_EQUAL "6.9.0")
  find_package(Qt6 6.4 REQUIRED GuiPrivate)
endif()
if(UNIX AND NOT APPLE)
  find_package(Qt6 6.4 REQUIRED COMPONENTS DBus)
  # X11 for WindowPicker (Linux/X11)
  find_package(X11 REQUIRED)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(mlt++ REQUIRED IMPORTED_TARGET mlt++-7>=7.36.0)

# The Vulkan preview imports frames through MLT's export API. That API is not
# in every MLT tree (master omits it), so detect the header and image format
# instead of comparing version numbers.
include(CheckCXXSourceCompiles)
get_target_property(MLT_INCLUDE_DIRS PkgConfig::mlt++ INTERFACE_INCLUDE_DIRECTORIES)
set(CMAKE_REQUIRED_INCLUDES "${MLT_INCLUDE_DIRS}")
# Re-run on every configure. Both MLT trees can share a version number, and
# CMake would otherwise keep the previous result after the headers change.
unset(SHOTCUT_MLT_VULKAN_EXPORT CACHE)
check_cxx_source_compiles("
#include <framework/mlt_vulkan_export.h>
#include <framework/mlt_types.h>
int main()
{
    mlt_vulkan_export_desc desc;
    desc.size = (int) sizeof(desc);
    mlt_image_format format = mlt_image_vulkan;
    return desc.size > 0 && format != mlt_image_none ? 0 : 1;
}
" SHOTCUT_MLT_VULKAN_EXPORT)
if(APPLE)
  unset(SHOTCUT_MLT_VULKAN_METAL CACHE)
  check_cxx_source_compiles("
#include <framework/mlt_vulkan_metal.h>
int main()
{
    mlt_vulkan_display_api display{};
    mlt_vulkan_metal_api metal{};
    return display.size == 0 && metal.size == 0 ? 0 : 1;
}
" SHOTCUT_MLT_VULKAN_METAL)
endif()
unset(CMAKE_REQUIRED_INCLUDES)
if(SHOTCUT_MLT_VULKAN_EXPORT)
  message(STATUS "MLT provides the Vulkan frame export API")
else()
  message(STATUS "MLT has no Vulkan frame export API; the Vulkan preview is disabled")
endif()
if(APPLE)
  if(SHOTCUT_MLT_VULKAN_METAL)
    message(STATUS "MLT provides the Metal Vulkan preview API")
  else()
    message(STATUS "MLT has no Metal Vulkan preview API; the Metal Vulkan preview is disabled")
  endif()
endif()
pkg_check_modules(FFTW IMPORTED_TARGET fftw3)
if(NOT FFTW_FOUND)
  pkg_check_modules(FFTW REQUIRED IMPORTED_TARGET fftw)
endif()

add_subdirectory(CuteLogger)
add_subdirectory(src)
add_subdirectory(translations)

if(NOT CMAKE_CROSSCOMPILING)
  set(API_DOCS_PATH "$ENV{PATH}")
  if(WIN32)
    set(API_DOCS_PATH "${CMAKE_INSTALL_PREFIX};${CMAKE_INSTALL_PREFIX}/bin;$<TARGET_FILE_DIR:CuteLogger>;${mlt++_LIBRARY_DIRS};$<TARGET_FILE_DIR:Qt6::Core>;${CMAKE_SOURCE_DIR}/drmingw/x64/bin;$ENV{PATH}")
  endif()
  add_custom_target(api-docs-check ALL
    COMMAND ${CMAKE_COMMAND} -E env "PATH=${API_DOCS_PATH}"
      $<TARGET_FILE:shotcut> --check-api-docs
    DEPENDS shotcut
    COMMENT "Checking shared API documentation completeness"
    VERBATIM
  )
  add_custom_target(shared-api-docs
    COMMAND ${CMAKE_COMMAND} -E env "PATH=${API_DOCS_PATH}"
      $<TARGET_FILE:shotcut> --generate-api-docs
      "${CMAKE_SOURCE_DIR}/docs/src/scripting-api.html.in"
      "${CMAKE_BINARY_DIR}/docs/scripting-api"
    DEPENDS shotcut
    COMMENT "Generating shared QML and MCP API documentation"
    VERBATIM
  )
endif()
if(UNIX AND NOT APPLE AND BUILD_MINIMAL_MEDIA_BACKEND)
  add_subdirectory(MinimalMediaBackend)
endif()

option(SHOTCUT_BUILD_TESTS "Build unit tests" OFF)
if(SHOTCUT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)

add_custom_target(codespell COMMAND
  cd "${CMAKE_SOURCE_DIR}" &&
  codespell -w -q 3
  -L shotcut,uint,seeked,really,prevent
  -S export-chapters.js,export-edl.js,CuteLogger,drmingw,node_modules,moc_*,index.theme,*.ts,three.min.js,three.js,jquery.js,rangy-*.js,Makefile,shotcut.pro,*.desktop
)

if(CLANG_FORMAT)
  # Formatting may change with different versions of clang-format.
  # Test new versions before changing the allowed version here to avoid
  # accidental broad changes to formatting.
  find_package(ClangFormat 14 EXACT)
  if(ClangFormat_FOUND)
    file(GLOB_RECURSE FORMAT_FILES "src/*.h" "src/*.c" "src/*.cpp")
    # exclude 3rd party & generated source from format checking
    list(FILTER FORMAT_FILES EXCLUDE REGEX "/.*/gpmf/GPMF_")
    list(FILTER FORMAT_FILES EXCLUDE REGEX "/.*/spatialmedia/")
    list(FILTER FORMAT_FILES EXCLUDE REGEX "/.*/defaultlayouts.h")
    list(FILTER FORMAT_FILES EXCLUDE REGEX "/.*/*_autogen/")
    # Passing every source on one command line exceeds the Windows limit.
    list(JOIN FORMAT_FILES "\n" FORMAT_FILES_LINES)
    set(FORMAT_FILES_LIST "${CMAKE_BINARY_DIR}/clang-format-files.txt")
    file(WRITE "${FORMAT_FILES_LIST}" "${FORMAT_FILES_LINES}\n")
    file(TO_CMAKE_PATH "${FORMAT_FILES_LIST}" FORMAT_FILES_LIST)
    add_custom_target(clang-format COMMAND
      ${CLANGFORMAT_EXECUTABLE} -style=file -i "@${FORMAT_FILES_LIST}"
    )
    add_custom_target(clang-format-check COMMAND
      ${CLANGFORMAT_EXECUTABLE} --dry-run --Werror -style=file -i "@${FORMAT_FILES_LIST}"
    )
  else()
    set(CLANG_FORMAT OFF)
  endif()
endif()

file(GLOB_RECURSE QML_SRC "src/qml/*.qml")
add_custom_target(qmlformat COMMAND
  ${CMAKE_PREFIX_PATH}/bin/qmlformat -i ${QML_SRC}
)

if(BUILD_DOCS)
  find_program(QDOC_EXECUTABLE qdoc
    PATHS
      "${Qt6_DIR}/../../.."
      "${CMAKE_PREFIX_PATH}"
    PATH_SUFFIXES bin
  )
  if(NOT QDOC_EXECUTABLE)
    message(FATAL_ERROR "qdoc not found. Install Qt documentation tools or set Qt6_DIR correctly.")
  endif()
  add_custom_target(docs
    COMMAND ${CMAKE_COMMAND} -E remove_directory ${CMAKE_BINARY_DIR}/docs/qml-api
    COMMAND ${QDOC_EXECUTABLE} ${CMAKE_SOURCE_DIR}/docs/qml-api.qdocconf
            --outputdir ${CMAKE_BINARY_DIR}/docs/qml-api
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Generating QDoc API documentation"
    VERBATIM
  )
  if(TARGET shared-api-docs)
    add_dependencies(docs shared-api-docs)
  endif()
endif()
