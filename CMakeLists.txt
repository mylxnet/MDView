cmake_minimum_required(VERSION 3.20)

# 版本号唯一来源：VERSION 文件
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" MDVIEW_VERSION_RAW)
string(STRIP "${MDVIEW_VERSION_RAW}" MDVIEW_VERSION)

project(MDView VERSION ${MDVIEW_VERSION} LANGUAGES CXX RC)

add_executable(MDView WIN32
    app/main.cpp
    app/edit.cpp
    app/gfx.cpp
    app/layout.cpp
    app/menu.cpp
    app/render.cpp
    app/scrollbar.cpp
    app/selection.cpp
    app/util.cpp
    app/md_parser.cpp
    res/app.rc
)

target_compile_features(MDView PRIVATE cxx_std_17)

target_compile_definitions(MDView PRIVATE
    UNICODE
    _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
    MDVIEW_VERSION="${MDVIEW_VERSION}"
)

target_compile_options(MDView PRIVATE
    -O2 -Wall -Wextra -Wno-unused-parameter
)

# 静态链接 + GUI 子系统 + 宽字符入口
target_link_options(MDView PRIVATE
    -municode
    -mwindows
    -static
    -static-libgcc
    -static-libstdc++
)

target_link_libraries(MDView PRIVATE
    d2d1
    dwrite
    ole32
    shell32
    comdlg32
    user32
    gdi32
    advapi32
)
