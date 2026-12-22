cmake_minimum_required(VERSION 3.20)
project(KubaTerm VERSION 1.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KUBATERM_BUILD_TESTS "Build SFTP transfer test executable" OFF)

set(KUBATERM_SOURCES
    src/main.cpp
    src/common.cpp
    src/config.cpp
    src/ssh_client.cpp
    src/sftp_client.cpp
    src/ghostty_vt.cpp
    src/terminal.cpp
    src/sftp_panel.cpp
    src/dialogs.cpp
    src/app.cpp
    src/app.rc
)

add_executable(KubaTerm WIN32 ${KUBATERM_SOURCES})

target_include_directories(KubaTerm PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(KubaTerm PRIVATE
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
    _WIN32_WINNT=0x0601
    WINVER=0x0601
)

if(MSVC)
    target_compile_options(KubaTerm PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:/utf-8 /W3 /EHsc>
    )
    target_link_options(KubaTerm PRIVATE
        /SUBSYSTEM:WINDOWS
        /ENTRY:wWinMainCRTStartup
    )
    # Manifest is already embedded via src/app.rc (1 24 "app.manifest")
    set_target_properties(KubaTerm PROPERTIES LINK_FLAGS "/MANIFEST:NO")
endif()

target_link_libraries(KubaTerm PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libssh2.lib"
    user32
    gdi32
    d2d1
    dwrite
    comctl32
    imm32
    ws2_32
    crypt32
    advapi32
    shell32
    ole32
    comdlg32
    uuid
    shlwapi
)

set_target_properties(KubaTerm PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_CURRENT_SOURCE_DIR}/bin"
)

add_custom_command(TARGET KubaTerm POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libs/ghostty-vt.dll"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libs/libssh2-1.dll"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libs/zlib1.dll"
        "$<TARGET_FILE_DIR:KubaTerm>"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:KubaTerm>/licenses"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/licenses/LICENSE"
        "$<TARGET_FILE_DIR:KubaTerm>/licenses/libssh2-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/licenses/zlib-LICENSE.txt"
        "$<TARGET_FILE_DIR:KubaTerm>/licenses/zlib-LICENSE.txt"
    COMMENT "Copying runtime DLLs and licenses..."
)

if(KUBATERM_BUILD_TESTS)
    add_executable(sftp_test
        tests/sftp_transfer_test.cpp
        src/common.cpp
        src/config.cpp
        src/ssh_client.cpp
        src/sftp_client.cpp
    )
    target_include_directories(sftp_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_compile_definitions(sftp_test PRIVATE
        UNICODE
        _UNICODE
        _CRT_SECURE_NO_WARNINGS
        _WIN32_WINNT=0x0601
        WINVER=0x0601
    )
    if(MSVC)
        target_compile_options(sftp_test PRIVATE /utf-8 /W3 /EHsc)
        target_link_options(sftp_test PRIVATE /SUBSYSTEM:CONSOLE /ENTRY:wmainCRTStartup)
    endif()
    target_link_libraries(sftp_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libssh2.lib"
        ws2_32
        user32
        gdi32
        shell32
        ole32
        crypt32
        advapi32
    )
endif()
