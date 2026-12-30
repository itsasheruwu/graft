cmake_minimum_required(VERSION 3.24)
if(POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT Embedded)
endif()
project(Graft VERSION 1.0.4 LANGUAGES CXX RC)
string(REPLACE "/Zi" "/Z7" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
if(NOT WIN32 OR NOT MSVC)
  message(FATAL_ERROR "Graft requires Windows and the MSVC C++ toolchain. Run .\\build.ps1.")
endif()
# Omit developer profile paths in distributed C++/WinRT error strings.
add_compile_definitions($<$<CONFIG:Release>:WINRT_NO_SOURCE_LOCATION>)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
foreach(package IN ITEMS WINUI FOUNDATION INTERACTIVE RUNTIME WEBVIEW)
  if(NOT DEFINED GRAFT_${package}_ROOT)
    message(FATAL_ERROR "Missing GRAFT_${package}_ROOT. Configure with .\\build.ps1.")
  endif()
  set(package_variable "GRAFT_${package}_ROOT")
  file(TO_CMAKE_PATH "${${package_variable}}" ${package_variable})
endforeach()
set(SDK_ROOT "C:/Program Files (x86)/Windows Kits/10" CACHE PATH "Windows SDK directory")
set(SDK_VERSION "10.0.26100.0" CACHE STRING "Windows SDK version")
find_program(CPPWINRT_EXE cppwinrt.exe HINTS "${SDK_ROOT}/bin/${SDK_VERSION}/x64" REQUIRED)
set(PROJECTION_DIR "${CMAKE_BINARY_DIR}/generated")
file(GLOB_RECURSE PROJECTION_METADATA CONFIGURE_DEPENDS
  "${GRAFT_WINUI_ROOT}/metadata/*.winmd"
  "${GRAFT_FOUNDATION_ROOT}/metadata/*.winmd"
  "${GRAFT_INTERACTIVE_ROOT}/metadata/10.0.18362.0/*.winmd")
add_custom_command(OUTPUT "${PROJECTION_DIR}/projection.stamp"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${PROJECTION_DIR}"
  COMMAND "${CPPWINRT_EXE}" -input "${GRAFT_WINUI_ROOT}/metadata"
    -input "${GRAFT_FOUNDATION_ROOT}/metadata"
    -input "${GRAFT_INTERACTIVE_ROOT}/metadata/10.0.18362.0"
    -input "${GRAFT_WEBVIEW_ROOT}/lib/Microsoft.Web.WebView2.Core.winmd"
    -reference "${SDK_ROOT}/UnionMetadata/${SDK_VERSION}/Windows.winmd"
    -output "${PROJECTION_DIR}" -base
  COMMAND "${CMAKE_COMMAND}" -E touch "${PROJECTION_DIR}/projection.stamp"
  DEPENDS ${PROJECTION_METADATA}
  COMMENT "Generating native C++/WinRT Windows App SDK projections" VERBATIM)
add_custom_target(GraftProjections DEPENDS "${PROJECTION_DIR}/projection.stamp")
file(GLOB GRAFT_SOURCES CONFIGURE_DEPENDS "src/*.cpp")
list(FILTER GRAFT_SOURCES EXCLUDE REGEX "native_host_main[.]cpp$")
add_executable(Graft WIN32 ${GRAFT_SOURCES} app.manifest resources/Graft.rc)
add_dependencies(Graft GraftProjections)
set(GRAFT_DISCORD_APPLICATION_ID "" CACHE STRING "Public Discord application ID for packaged builds")
if(NOT GRAFT_DISCORD_APPLICATION_ID STREQUAL "")
  string(LENGTH "${GRAFT_DISCORD_APPLICATION_ID}" id_length)
  if(NOT GRAFT_DISCORD_APPLICATION_ID MATCHES "^[1-9][0-9]+$" OR id_length LESS 17 OR id_length GREATER 20)
    message(FATAL_ERROR "GRAFT_DISCORD_APPLICATION_ID must be a public numeric application ID")
  endif()
  target_compile_definitions(Graft PRIVATE GRAFT_DISCORD_APPLICATION_ID=L\"${GRAFT_DISCORD_APPLICATION_ID}\")
endif()
target_compile_definitions(Graft PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(Graft PRIVATE /W4 /permissive- /EHsc /bigobj /utf-8 /Zc:__cplusplus)
target_include_directories(Graft PRIVATE "${PROJECTION_DIR}" "src" "resources"
  "${GRAFT_WINUI_ROOT}/include" "${GRAFT_FOUNDATION_ROOT}/include"
  "${GRAFT_INTERACTIVE_ROOT}/include" "${GRAFT_RUNTIME_ROOT}/include"
  "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
target_link_libraries(Graft PRIVATE
  "${GRAFT_FOUNDATION_ROOT}/lib/native/x64/Microsoft.WindowsAppRuntime.Bootstrap.lib"
  windowsapp runtimeobject ole32 user32 shell32 comctl32 dwmapi gdi32 gdiplus oleaut32 uiautomationcore shlwapi advapi32
  winhttp bcrypt crypt32 ws2_32 powrprof)
add_custom_command(TARGET Graft POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${GRAFT_FOUNDATION_ROOT}/runtimes/win-x64/native/Microsoft.WindowsAppRuntime.Bootstrap.dll"
    "$<TARGET_FILE_DIR:Graft>" VERBATIM)
add_custom_command(TARGET Graft POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:Graft>/resources"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/graft-spotify-bridge.js"
    "$<TARGET_FILE_DIR:Graft>/resources/graft-spotify-bridge.js"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/discord-codex.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/discord-claude-code.png"
    "$<TARGET_FILE_DIR:Graft>/resources"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/graft-256.png"
    "$<TARGET_FILE_DIR:Graft>/resources/graft-256.png"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/graft.ico"
    "$<TARGET_FILE_DIR:Graft>/resources/graft.ico"
  VERBATIM)
add_custom_target(GraftExtension
  COMMAND "${CMAKE_COMMAND}" "-DDEST=$<TARGET_FILE_DIR:Graft>/Extension"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/PrepareExtension.cmake"
  VERBATIM)
add_dependencies(Graft GraftExtension)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT Graft)

add_executable(GraftIntegrationCli tools/IntegrationCli.cpp src/Services.cpp src/State.cpp src/NativeHost.cpp)
target_compile_features(GraftIntegrationCli PRIVATE cxx_std_20)
target_compile_definitions(GraftIntegrationCli PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(GraftIntegrationCli PRIVATE /W4 /permissive- /EHsc /utf-8)
target_include_directories(GraftIntegrationCli PRIVATE src "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
target_link_libraries(GraftIntegrationCli PRIVATE windowsapp runtimeobject advapi32 shell32 ole32 user32 winhttp bcrypt ws2_32 powrprof)



# Chrome native messaging must use a console process with binary stdin/stdout.
# It intentionally has no WinUI dependency or Windows App Runtime bootstrap.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/State.cpp" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/NativeHost.cpp")
  add_executable(GraftNativeHost src/native_host_main.cpp src/State.cpp src/NativeHost.cpp)
  target_compile_features(GraftNativeHost PRIVATE cxx_std_20)
  target_compile_definitions(GraftNativeHost PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(GraftNativeHost PRIVATE /W4 /permissive- /EHsc /utf-8)
  target_include_directories(GraftNativeHost PRIVATE src "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
  target_link_libraries(GraftNativeHost PRIVATE windowsapp runtimeobject advapi32 shell32 ole32 user32)
  include(CTest)
  if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/StateTests.cpp")
    add_executable(GraftStateTests tests/StateTests.cpp src/State.cpp src/NativeHost.cpp)
    target_compile_features(GraftStateTests PRIVATE cxx_std_20)
    target_compile_definitions(GraftStateTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(GraftStateTests PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_include_directories(GraftStateTests PRIVATE src "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
    target_link_libraries(GraftStateTests PRIVATE windowsapp runtimeobject advapi32 shell32 ole32 user32)
    add_test(NAME GraftStateTests COMMAND GraftStateTests)
    add_executable(GraftAgentPresenceTests tests/AgentPresenceTests.cpp src/AgentPresence.cpp)
    target_compile_definitions(GraftAgentPresenceTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(GraftAgentPresenceTests PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_include_directories(GraftAgentPresenceTests PRIVATE src "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
    target_link_libraries(GraftAgentPresenceTests PRIVATE windowsapp runtimeobject ole32)
    add_test(NAME GraftAgentPresenceTests COMMAND GraftAgentPresenceTests)
    set_tests_properties(GraftAgentPresenceTests PROPERTIES TIMEOUT 15)
  endif()
  if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/ServiceLogicTests.cpp")
    add_executable(GraftServiceLogicTests tests/ServiceLogicTests.cpp)
    target_compile_features(GraftServiceLogicTests PRIVATE cxx_std_20)
    target_compile_options(GraftServiceLogicTests PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_include_directories(GraftServiceLogicTests PRIVATE src)
    add_test(NAME GraftServiceLogicTests COMMAND GraftServiceLogicTests)
  endif()
  if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/ServicesTests.cpp")
    add_executable(GraftServicesTests tests/ServicesTests.cpp src/Services.cpp src/State.cpp)
    target_compile_features(GraftServicesTests PRIVATE cxx_std_20)
    target_compile_definitions(GraftServicesTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(GraftServicesTests PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_include_directories(GraftServicesTests PRIVATE src "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
    target_link_libraries(GraftServicesTests PRIVATE windowsapp runtimeobject advapi32 shell32 ole32 user32 winhttp bcrypt ws2_32 powrprof)
    add_test(NAME GraftServicesTests COMMAND GraftServicesTests)
  endif()
  if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/LidLogicTests.cpp")
    add_executable(GraftLidLogicTests tests/LidLogicTests.cpp)
    target_compile_features(GraftLidLogicTests PRIVATE cxx_std_20)
    target_compile_options(GraftLidLogicTests PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_include_directories(GraftLidLogicTests PRIVATE src)
    add_test(NAME GraftLidLogicTests COMMAND GraftLidLogicTests)
  endif()
  if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CodexIntegrationTests.cpp")
    add_executable(GraftCodexIntegrationTests tests/CodexIntegrationTests.cpp src/CodexIntegration.cpp src/State.cpp)
    target_compile_features(GraftCodexIntegrationTests PRIVATE cxx_std_20)
    target_compile_definitions(GraftCodexIntegrationTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(GraftCodexIntegrationTests PRIVATE /W4 /permissive- /EHsc /utf-8)
    target_include_directories(GraftCodexIntegrationTests PRIVATE src "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
    target_link_libraries(GraftCodexIntegrationTests PRIVATE windowsapp runtimeobject advapi32 shell32 ole32 user32 bcrypt)
    add_test(NAME GraftCodexIntegrationTests COMMAND GraftCodexIntegrationTests)
  endif()
  find_program(NODE_EXE node)
  if(BUILD_TESTING AND NODE_EXE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpotifyBridgeTests.mjs")
    add_test(NAME GraftExtensionTests COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/ExtensionTests.mjs" "$<TARGET_FILE_DIR:Graft>/Extension")
    add_test(NAME GraftSpotifyBridgeTests COMMAND "${NODE_EXE}" --test "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpotifyBridgeTests.mjs")
  endif()
endif()

if(BUILD_TESTING)
  add_executable(GraftTaskbarTests tests/TaskbarTests.cpp src/TaskbarMeters.cpp)
  target_compile_definitions(GraftTaskbarTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(GraftTaskbarTests PRIVATE /W4 /permissive- /EHsc /utf-8)
  target_include_directories(GraftTaskbarTests PRIVATE src "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
  target_link_libraries(GraftTaskbarTests PRIVATE windowsapp runtimeobject gdiplus gdi32 user32 ole32 oleaut32 uiautomationcore)
  add_test(NAME GraftTaskbarTests COMMAND GraftTaskbarTests)
endif()

target_compile_definitions(Graft PRIVATE GRAFT_VERSION="${PROJECT_VERSION}")
function(graft_updater target)
  add_executable(${target} tools/UpdateMain.cpp src/Updates.cpp src/State.cpp)
  target_compile_definitions(${target} PRIVATE GRAFT_VERSION="${PROJECT_VERSION}" UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(${target} PRIVATE /W4 /permissive- /EHsc /utf-8)
  target_include_directories(${target} PRIVATE src "${SDK_ROOT}/Include/${SDK_VERSION}/cppwinrt")
  target_link_libraries(${target} PRIVATE windowsapp runtimeobject advapi32 shell32 ole32 user32 bcrypt winhttp crypt32)
endfunction()
graft_updater(GraftUpdater)
if(BUILD_TESTING)
  graft_updater(GraftUpdateTests)
  target_compile_definitions(GraftUpdateTests PRIVATE GRAFT_UPDATE_TEST)
  add_test(NAME GraftUpdateTests COMMAND GraftUpdateTests --test)
endif()
