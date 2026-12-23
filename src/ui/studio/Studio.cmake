# The desktop and the native settings editor work without an Edge runtime.
# Accept only this exact SDK, supplied locally; configuring never fetches tools.
set(AERONEST_WEBVIEW2_PACKAGE "" CACHE FILEPATH "Optional Microsoft.Web.WebView2 1.0.4402.50 nupkg")
# Use the same embedded, first-party marks in production and the native previews.
function(aeronest_agent_art target)
    set(dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/art/agents")
    qt_add_resources(${target} "agent_art" PREFIX "/studio/agents" BASE "${dir}" FILES
        "${dir}/openai.png" "${dir}/claude.png" "${dir}/antigravity.png"
        "${dir}/hermes.png" "${dir}/deepseek.ico")
endfunction()

function(aeronest_studio target)
    aeronest_agent_art(${target})
    set(studio "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    target_link_libraries(${target} PRIVATE winsqlite3 Ole32 Uuid Iphlpapi Ws2_32 WindowsApp Sapi Crypt32 Dwmapi CoreMessaging D2d1)
    target_sources(${target} PRIVATE "${studio}/Island.cpp" "${studio}/Frost.cpp" "${studio}/FrostFilm.cpp"
        "${studio}/Dashboard.cpp" "${studio}/DashboardFace.cpp"
        "${studio}/DashboardDialogs.cpp" "${studio}/rail/Tools.cpp"
        "${studio}/TranslatorKit.cpp" "${studio}/TranslatorPlatform.cpp"
        "${studio}/Translator.cpp" "${studio}/TranslatorActions.cpp" "${studio}/rail/Translation.cpp" "${studio}/rail/TranslationWire.cpp"
        "${studio}/rail/Event.cpp" "${studio}/rail/Feed.cpp"
        "${studio}/rail/Ledger.cpp" "${studio}/rail/Placement.cpp"
        "${studio}/rail/Interaction.cpp" "${studio}/rail/Options.cpp" "${studio}/rail/Runtime.cpp"
        "${studio}/rail/CodexStream.cpp" "${studio}/rail/Progress.cpp" "${studio}/rail/SessionCatalog.cpp" "${studio}/rail/Usage.cpp")
    target_include_directories(${target} PRIVATE "${studio}")
    if(NOT AERONEST_WEBVIEW2_PACKAGE)
        find_package(Qt6 6.10.3 EXACT REQUIRED COMPONENTS Svg)
        target_sources(${target} PRIVATE "${studio}/InstantStudio.cpp")
        target_link_libraries(${target} PRIVATE Qt6::Svg)
        target_compile_definitions(${target} PRIVATE AERONEST_INSTANT_STUDIO=1)
        qt_add_resources(${target} "instant_art" PREFIX "/studio" BASE "${studio}/art"
            FILES "${studio}/art/vista.svg" "${studio}/art/icons.json")
        qt_add_resources(${target} "instant_brand" PREFIX "/studio" BASE "${studio}/../../../resources"
            FILES "${studio}/../../../resources/AeroNest.svg")
        message(STATUS "AeroNest: native Studio settings (no browser or profile)")
        return()
    endif()
    # Legacy local web renderer, only when the developer explicitly supplies the SDK.
    target_sources(${target} PRIVATE "${studio}/StudioWindow.cpp")
    file(SHA256 "${AERONEST_WEBVIEW2_PACKAGE}" sdk_hash)
    if(NOT sdk_hash STREQUAL "ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b")
        message(FATAL_ERROR "WebView2 SDK mismatch. Supply Microsoft.Web.WebView2 1.0.4402.50.")
    endif()
    set(sdk "${CMAKE_CURRENT_BINARY_DIR}/webview")
    if(NOT EXISTS "${sdk}/${sdk_hash}.verified")
        file(ARCHIVE_EXTRACT INPUT "${AERONEST_WEBVIEW2_PACKAGE}" DESTINATION "${sdk}"
            PATTERNS "build/native/include/*" "build/native/x64/WebView2LoaderStatic.lib" "LICENSE.txt")
        if(NOT EXISTS "${sdk}/build/native/x64/WebView2LoaderStatic.lib" OR NOT EXISTS "${sdk}/build/native/include/WebView2.h" OR NOT EXISTS "${sdk}/LICENSE.txt")
            message(FATAL_ERROR "WebView2 SDK files missing")
        endif()
        file(WRITE "${sdk}/${sdk_hash}.verified" "1.0.4402.50")
    endif()
    target_compile_definitions(${target} PRIVATE AERONEST_WEBVIEW2=1)
    target_include_directories(${target} SYSTEM PRIVATE "${sdk}/build/native/include")
    target_link_libraries(${target} PRIVATE "${sdk}/build/native/x64/WebView2LoaderStatic.lib" version shlwapi ole32 user32)
    qt_add_resources(${target} "aero_studio" PREFIX "/studio" BASE "${studio}/web"
        FILES "${studio}/web/index.html" "${studio}/web/studio.css" "${studio}/web/studio.js")
    message(STATUS "AeroNest: local Studio settings + native fallback")
endfunction()
