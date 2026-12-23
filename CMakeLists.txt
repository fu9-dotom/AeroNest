cmake_minimum_required(VERSION 3.21)
project(AeroNest VERSION 1.0.0 LANGUAGES CXX RC)
if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "AeroNest requires MSVC and a Windows x64 toolchain.")
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.10.3 EXACT REQUIRED COMPONENTS Core Gui Widgets WidgetsPrivate Network)

# Build the pinned production-only Ela source bundled with this checkout.
# Keep Qt's generators local: NativeCardsV3Bridge is not a Qt target.
function(aeronest_add_ela)
    set(QT_VERSION_MAJOR 6)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTOUIC ON)
    set(CMAKE_AUTORCC ON)
    set(ELAWIDGETTOOLS_BUILD_STATIC_LIB OFF CACHE BOOL "Build static library." FORCE)
    add_subdirectory(third_party/ElaWidgetTools)
    target_compile_options(ElaWidgetTools PRIVATE /utf-8)
endfunction()
aeronest_add_ela()

add_library(NativeCardsV3Bridge SHARED src/bridge/Bridge.cpp)
set_property(TARGET NativeCardsV3Bridge PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_compile_definitions(NativeCardsV3Bridge PRIVATE UNICODE _UNICODE NOMINMAX)
target_compile_options(NativeCardsV3Bridge PRIVATE /utf-8 /EHsc /W4)
target_link_libraries(NativeCardsV3Bridge PRIVATE Shell32 Ole32 OleAut32 Uuid User32 Advapi32 Bcrypt Comctl32)

set(AERONEST_ICON "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.ico")
configure_file(resources/AppResources.rc.in "${CMAKE_CURRENT_BINARY_DIR}/AppResources.rc" @ONLY)
file(GLOB MEMO_SOURCES CONFIGURE_DEPENDS "src/ui/memo/*.cpp")
qt_add_executable(AeroNest WIN32 src/ui/App.cpp ${MEMO_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/AppResources.rc")
target_include_directories(AeroNest PRIVATE src/ui src/ui/memo src/core src/bridge)
target_compile_options(AeroNest PRIVATE /utf-8 /EHsc /W4)
target_link_libraries(AeroNest PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Shell32 Ole32 OleAut32 Uuid User32 Advapi32 Comctl32 Gdi32 Dwmapi Uxtheme Bcrypt Uiautomationcore Shlwapi)
target_link_libraries(AeroNest PRIVATE Ela::WidgetTools)
include(src/ui/studio/Studio.cmake)
aeronest_studio(AeroNest)
add_custom_command(TARGET AeroNest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:ElaWidgetTools>" "$<TARGET_FILE_DIR:AeroNest>"
    COMMENT "Deploying the matching ElaWidgetTools runtime")
target_link_options(AeroNest PRIVATE /MANIFEST:EMBED "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/resources/native.manifest")
add_dependencies(AeroNest NativeCardsV3Bridge)

add_executable(NativeLayoutUtility src/tools/LayoutUtility.cpp)
target_include_directories(NativeLayoutUtility PRIVATE src/core src/ui src/ui/memo src/bridge)
target_compile_options(NativeLayoutUtility PRIVATE /utf-8 /EHsc /W4)
target_link_libraries(NativeLayoutUtility PRIVATE Qt6::Core Qt6::Gui Shell32 Ole32 OleAut32 Uuid User32 Advapi32 Comctl32 Gdi32)
# Opt-in local MCP stdio projector. The desktop app never starts this process.
add_executable(AeroNestStatus src/tools/StatusRelay.cpp src/ui/studio/rail/Event.cpp)
target_include_directories(AeroNestStatus PRIVATE src/ui/studio)
target_compile_options(AeroNestStatus PRIVATE /utf-8 /EHsc /W4)
target_link_libraries(AeroNestStatus PRIVATE Qt6::Core Qt6::Network)
# Production targets only. Regression tools and local diagnostics are not part
# of this repository or its default build.
