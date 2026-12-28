cmake_minimum_required(VERSION 3.16)

set(TPSTUB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../tp_stub CACHE PATH "Path to tp_stub directory")

# STOVE PC SDK 3.x は x64 版しか無い
# (単体ビルドではこの時点で project() 前なので、先に言語を有効にして判定する)
if(NOT CMAKE_PROJECT_NAME)
    project(krkrstove_standalone C CXX)
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "krkrstove: STOVE PC SDK 3.x is x64 only")
endif()

# SDK の場所は環境変数 STOVE_PCSDK で渡す (Include / lib / dll があるフォルダ)
if(NOT DEFINED ENV{STOVE_PCSDK})
    message(FATAL_ERROR "ERR: Please set environmental variable: STOVE_PCSDK")
endif()
file(TO_CMAKE_PATH "$ENV{STOVE_PCSDK}" STOVE_PCSDK)

# 他のプラグインと同じく CRT は静的リンク
if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

include(${TPSTUB_DIR}/krkrz.cmake)

krkrz_plugin(krkrstove
    NCBIND
    SOURCES
        Main.cpp
        resource.h
        resource.rc
    LIBRARIES
        BaseSDK
)
# ※ krkrz_plugin() は function の中で project() を呼ぶので、ここではターゲット名を直接書く
target_compile_features(krkrstove PRIVATE cxx_std_17)
target_include_directories(krkrstove PRIVATE "${STOVE_PCSDK}/Include")
target_link_directories(krkrstove PUBLIC "${STOVE_PCSDK}/lib/x64")
