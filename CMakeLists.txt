cmake_minimum_required(VERSION 3.29)

project(ChromeIBM
    VERSION 0.1.0
    DESCRIPTION "xd"
    LANGUAGES CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "ChromeIBM x64 only.")
endif()

if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    message(FATAL_ERROR "ChromeIBM requires clang++ (GNU-style driver), not ${CMAKE_CXX_COMPILER}.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_LINKER_TYPE LLD)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

option(IBM_BUILD_INJECTOR "Build the manual-map injector" ON)

add_library(ibm INTERFACE)
add_library(ibm::ibm ALIAS ibm)

target_include_directories(ibm INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_definitions(ibm INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_features(ibm INTERFACE cxx_std_23)

add_library(ibm_runtime STATIC
    src/rt/rt.cpp
    src/rt/dll_entry.cpp
    src/rt/exe_entry.cpp
    src/rt/new.cpp)
add_library(ibm::runtime ALIAS ibm_runtime)
set_source_files_properties(src/rt/rt.cpp PROPERTIES COMPILE_OPTIONS "-ffreestanding")

set(IBM_TINY_COMPILE_OPTIONS
    -fno-exceptions
    -fno-rtti
    -fno-stack-protector
    -fno-threadsafe-statics
    -ffunction-sections
    -fdata-sections
    $<$<NOT:$<CONFIG:Debug>>:-Oz>
    $<$<NOT:$<CONFIG:Debug>>:-flto=thin>)

target_compile_options(ibm_runtime PRIVATE ${IBM_TINY_COMPILE_OPTIONS})
target_compile_options(ibm_runtime INTERFACE ${IBM_TINY_COMPILE_OPTIONS})
target_compile_definitions(ibm_runtime PUBLIC _HAS_EXCEPTIONS=0)
target_link_libraries(ibm_runtime PUBLIC ibm::ibm)

target_link_libraries(ibm_runtime INTERFACE -Wl,/MANIFEST:NO)
target_link_options(ibm_runtime INTERFACE
    $<$<NOT:$<CONFIG:Debug>>:-flto=thin>
    LINKER:/NODEFAULTLIB
    LINKER:/OPT:REF
    LINKER:/OPT:ICF
    LINKER:/MERGE:.rdata=.text
    LINKER:/MERGE:.pdata=.text
    LINKER:/EMITPOGOPHASEINFO
    LINKER:/Brepro)

add_library(ibm_warnings INTERFACE)
target_compile_options(ibm_warnings INTERFACE -Wall -Wextra -Wshadow -Wno-unused-parameter)

function(ibm_add_module name)
    add_library(${name} SHARED ${ARGN})
    target_link_libraries(${name} PRIVATE ibm::runtime)
    target_link_options(${name} PRIVATE LINKER:/ENTRY:_DllMainCRTStartup)
endfunction()

function(ibm_add_executable name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE ibm::runtime)
    target_link_options(${name} PRIVATE LINKER:/ENTRY:wmainCRTStartup LINKER:/SUBSYSTEM:CONSOLE)
endfunction()

set_source_files_properties(injector/loader.cpp PROPERTIES
    COMPILE_OPTIONS "-fno-lto;-fno-builtin;-fno-jump-tables;-fno-asynchronous-unwind-tables")

if(IBM_BUILD_INJECTOR)
    ibm_add_executable(ibm_inject injector/main.cpp injector/mapper.cpp injector/loader.cpp)
    target_link_libraries(ibm_inject PRIVATE ibm_warnings)
    target_compile_options(ibm_inject PRIVATE -Oz)
    target_link_options(ibm_inject PRIVATE LINKER:/MERGE:.ibm=.text)
    set_target_properties(ibm_inject PROPERTIES OUTPUT_NAME "ibm-inject")
endif()

option(IBM_BUILD_CHROMETOOLS "Build chrometools (dom-session.dll, domctl.exe)" ON)

if(IBM_BUILD_CHROMETOOLS)
    ibm_add_module(ibm_dom_session chrometools/dom_session.cpp injector/mapper.cpp injector/loader.cpp)
    target_link_libraries(ibm_dom_session PRIVATE ibm_warnings)
    target_link_options(ibm_dom_session PRIVATE LINKER:/MERGE:.ibm=.text)
    set_target_properties(ibm_dom_session PROPERTIES OUTPUT_NAME "dom-session")

    ibm_add_executable(ibm_domctl chrometools/domctl.cpp)
    target_link_libraries(ibm_domctl PRIVATE ibm_warnings)
    set_target_properties(ibm_domctl PROPERTIES OUTPUT_NAME "domctl")
endif()
