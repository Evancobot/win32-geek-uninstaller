cmake_minimum_required(VERSION 3.20)
project(unst LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(UNST_SOURCES
    src/app/main.cpp
    src/app/single_instance.cpp
    src/ui/main_window.cpp
    src/ui/properties_dialog.cpp
    src/ui/about_dialog.cpp
    src/ui/theme.cpp
    src/core/classifier.cpp
    src/core/program_service.cpp
    src/core/enrichment_service.cpp
    src/platform/registry.cpp
    src/platform/program_enumerator.cpp
    src/platform/size_calculator.cpp
    src/platform/icon_resolver.cpp
    src/infra/string_utils.cpp
    src/infra/settings.cpp
    src/infra/enrich_cache.cpp
    src/infra/app_strings.cpp
    res/app.rc)

add_executable(unst WIN32 ${UNST_SOURCES})

target_include_directories(unst PRIVATE src)

# rc.exe resolves "app.manifest" relative to its own working directory, which
# is not guaranteed to be res/; add it explicitly.
set_source_files_properties(res/app.rc PROPERTIES INCLUDE_DIRECTORIES
    "${CMAKE_CURRENT_SOURCE_DIR}/res")

target_compile_definitions(unst PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    _CRT_SECURE_NO_WARNINGS)

if(MSVC)
    # /W4 零警告目标；静态 CRT，免 VC 运行库依赖
    target_compile_options(unst PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /WX-)
    set_property(TARGET unst PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    # 清单通过 app.rc 内嵌，关闭链接器自动清单避免重复
    target_link_options(unst PRIVATE /MANIFEST:NO)
endif()

target_link_libraries(unst PRIVATE
    comctl32 shlwapi advapi32 shell32 user32 gdi32 ole32
    comdlg32 dwmapi)

# 发布物命名：x86 -> unst.exe，x64 -> unst64.exe
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set_target_properties(unst PROPERTIES OUTPUT_NAME "unst64")
else()
    set_target_properties(unst PROPERTIES OUTPUT_NAME "unst")
endif()
