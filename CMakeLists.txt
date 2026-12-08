cmake_minimum_required(VERSION 3.22)
project(lan_kvm VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(LAN_KVM_BUILD_TESTS "Build protocol and state-machine tests" ON)
option(LAN_KVM_BUILD_APP "Build the desktop agent" ON)

include(GNUInstallDirs)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)

add_library(lan_kvm_core
    src/codec.cpp
    src/connection.cpp
    src/discovery.cpp
    src/input_router.cpp
    src/clipboard_sync.cpp
    src/session.cpp
    src/settings.cpp
    src/app_controller.cpp
)

target_include_directories(lan_kvm_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(lan_kvm_core PRIVATE OpenSSL::Crypto)

if(WIN32)
    target_link_libraries(lan_kvm_core PRIVATE ws2_32 iphlpapi)
elseif(APPLE)
    target_link_libraries(lan_kvm_core PRIVATE
        "-framework CoreFoundation"
        "-framework CoreGraphics"
        "-framework ApplicationServices"
    )
endif()

if(APPLE)
    add_library(lan_kvm_macos
        src/platform/macos_input.mm
        src/platform/macos_clipboard.mm
    )
    target_include_directories(lan_kvm_macos PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(lan_kvm_macos PRIVATE
        "-framework AppKit"
        "-framework CoreFoundation"
        "-framework CoreGraphics"
        "-framework ApplicationServices"
    )
    target_compile_definitions(lan_kvm_macos PRIVATE LAN_KVM_PLATFORM_MACOS=1)
    set_target_properties(lan_kvm_macos PROPERTIES CXX_STANDARD 20)
endif()

if(WIN32)
    add_library(lan_kvm_windows
        src/platform/windows_input.cpp
        src/platform/windows_clipboard.cpp
    )
    target_include_directories(lan_kvm_windows PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(lan_kvm_windows PRIVATE user32 shell32 ole32)
    target_compile_definitions(lan_kvm_windows PRIVATE LAN_KVM_PLATFORM_WINDOWS=1 UNICODE _UNICODE)
endif()

if(LAN_KVM_BUILD_APP)
    add_executable(lan-kvm-agent src/main.cpp)
    target_link_libraries(lan-kvm-agent PRIVATE lan_kvm_core)
    if(APPLE)
        target_link_libraries(lan-kvm-agent PRIVATE lan_kvm_macos)
    elseif(WIN32)
        target_link_libraries(lan-kvm-agent PRIVATE lan_kvm_windows)
    endif()
    if(UNIX AND NOT APPLE)
        target_link_libraries(lan-kvm-agent PRIVATE pthread)
    endif()
endif()

if(APPLE)
    add_executable(lan-kvm-desktop MACOSX_BUNDLE src/desktop_macos.mm)
    target_include_directories(lan-kvm-desktop PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(lan-kvm-desktop PRIVATE lan_kvm_core lan_kvm_macos
        "-framework AppKit"
        "-framework CoreFoundation"
        "-framework CoreGraphics"
        "-framework ApplicationServices"
    )
    set_target_properties(lan-kvm-desktop PROPERTIES
        MACOSX_BUNDLE_BUNDLE_NAME "LAN KVM"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.xthings.lankvm"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/macos/Info.plist"
    )
    add_custom_command(TARGET lan-kvm-desktop POST_BUILD
        COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:lan-kvm-desktop>"
        COMMENT "Signing LAN KVM app bundle"
    )
elseif(WIN32)
    add_executable(lan-kvm-desktop WIN32 src/desktop_windows.cpp)
    target_include_directories(lan-kvm-desktop PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(lan-kvm-desktop PRIVATE lan_kvm_core lan_kvm_windows comctl32)
    set_target_properties(lan-kvm-desktop PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(LAN_KVM_BUILD_TESTS)
    enable_testing()
    add_executable(lan-kvm-tests tests/core_tests.cpp)
    target_link_libraries(lan-kvm-tests PRIVATE lan_kvm_core)
    add_test(NAME lan-kvm-core COMMAND lan-kvm-tests)
endif()

install(TARGETS lan-kvm-agent RUNTIME DESTINATION bin OPTIONAL)
if(APPLE)
    install(TARGETS lan-kvm-desktop BUNDLE DESTINATION . OPTIONAL)
elseif(WIN32)
    install(TARGETS lan-kvm-desktop RUNTIME DESTINATION bin OPTIONAL)
endif()
install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DOCDIR} OPTIONAL)
