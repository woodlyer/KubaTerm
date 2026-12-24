cmake_minimum_required(VERSION 3.20)
project(KubaTerm VERSION 1.0.0 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" KUBATERM_VERSION)
string(STRIP "${KUBATERM_VERSION}" KUBATERM_VERSION)
string(REPLACE "." ";" _kuba_vparts "${KUBATERM_VERSION}")
list(GET _kuba_vparts 0 KUBATERM_VERSION_MAJOR)
list(GET _kuba_vparts 1 KUBATERM_VERSION_MINOR)
list(GET _kuba_vparts 2 KUBATERM_VERSION_PATCH)
set(KUBATERM_VERSION_COMMA "${KUBATERM_VERSION_MAJOR},${KUBATERM_VERSION_MINOR},${KUBATERM_VERSION_PATCH},0")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/version.h.in" "${CMAKE_CURRENT_BINARY_DIR}/KubaTermVersion.h" @ONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/src/version.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)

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
    src/editor.cpp
    src/highlight_syntax.cpp
    src/markdown.cpp
    src/webview_preview.cpp
    src/app.rc
)

set(KUBATERM_GHOSTTY_DLL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libs/ghostty-vt.dll")
set(KUBATERM_LIBSSH2_DLL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libs/libssh2-1.dll")
set(KUBATERM_ZLIB_DLL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libs/zlib1.dll")
set(KUBATERM_LICENSE_LIBSSH2 "${CMAKE_CURRENT_SOURCE_DIR}/third_party/licenses/LICENSE")
set(KUBATERM_LICENSE_ZLIB "${CMAKE_CURRENT_SOURCE_DIR}/third_party/licenses/zlib-LICENSE.txt")
set(KUBATERM_LICENSE_SCINTILLA "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/License.txt")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime_assets.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/runtime_assets.rc"
    @ONLY
)

file(GLOB SCINTILLA_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/src/*.cxx"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/lexlib/*.cxx"
)
list(REMOVE_ITEM SCINTILLA_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/src/Catalogue.cxx")
add_library(scintilla STATIC
    ${SCINTILLA_SOURCES}
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/win32/HanjaDic.cxx"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/win32/PlatWin.cxx"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/win32/ScintillaWin.cxx"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/win32/KubaCatalogueStub.cxx"
)
target_include_directories(scintilla PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/scintilla/lexlib"
)
target_compile_definitions(scintilla PRIVATE
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
    NOMINMAX
    _WIN32_WINNT=0x0601
    WINVER=0x0601
)
if(MSVC)
    target_compile_options(scintilla PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8 /W0 /EHsc>)
    set_target_properties(scintilla PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded")
endif()

add_executable(KubaTerm WIN32 ${KUBATERM_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/runtime_assets.rc" "${CMAKE_CURRENT_BINARY_DIR}/version.rc")

target_include_directories(KubaTerm PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/md4c"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/include"
)

target_sources(KubaTerm PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/md4c/md4c.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/md4c/md4c-html.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/md4c/entity.c"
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
        $<$<COMPILE_LANGUAGE:C>:/utf-8 /W0>
    )
    target_link_options(KubaTerm PRIVATE
        /SUBSYSTEM:WINDOWS
        /ENTRY:wWinMainCRTStartup
        /DELAYLOAD:libssh2-1.dll
    )
    # Manifest is already embedded via src/app.rc (1 24 "app.manifest")
    set_target_properties(KubaTerm PROPERTIES
        LINK_FLAGS "/MANIFEST:NO"
        MSVC_RUNTIME_LIBRARY "MultiThreaded"
    )
endif()

target_link_libraries(KubaTerm PRIVATE
    scintilla
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/lib/WebView2LoaderStatic.lib"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libssh2.lib"
    delayimp
    bcrypt
    user32
    gdi32
    msimg32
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
    version
)

set_target_properties(KubaTerm PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_CURRENT_SOURCE_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_CURRENT_SOURCE_DIR}/bin"
)


if(KUBATERM_BUILD_TESTS)
    add_executable(sftp_test
        tests/sftp_transfer_test.cpp
        src/common.cpp
        src/config.cpp
        src/highlight_syntax.cpp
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
        bcrypt
        ws2_32
        user32
        gdi32
        shell32
        ole32
        crypt32
        advapi32
    )
endif()
