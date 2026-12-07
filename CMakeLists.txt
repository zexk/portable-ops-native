cmake_minimum_required(VERSION 3.20)
project(PortableOpsNative VERSION 0.1.0 LANGUAGES C CXX)

# PortableKit brings the recompiler, the runtime and the system layer, and
# defines portablekit_add_game(). It builds one game per configured tree, so
# each edition gets its own build directory:
#   cmake -S . -B out/po  -G Ninja -DMGS_EDITION=po
#   cmake -S . -B out/pop -G Ninja -DMGS_EDITION=pop
# -eu and -jp are each game's European and Japanese releases.
set(MGS_EDITION "po" CACHE STRING "Edition to build: po, po-eu or po-jp (Portable Ops), pop, pop-eu or pop-jp (Portable Ops+)")
set_property(CACHE MGS_EDITION PROPERTY STRINGS po po-eu po-jp pop pop-eu pop-jp)
# Stage and module code at -O1 rather than PortableKit's -Os: with GCC 16.2 it
# compiles in about half the time with smaller objects, and guest time in a
# PO stage was unchanged (docs/BUILDING.md).
set(PSPRECOMP_OVERLAY_OPT_LEVEL "1" CACHE STRING "Optimization level for generated module units (0, 1, 2, 3 or s)")

add_subdirectory(portablekit)
# PortableKit's own setting stays in its directory; the packagers read the
# game's compile commands too.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MGS_EDITION MATCHES "^po(-eu|-jp)?$")
    set(target PortableOpsNative)
    set(profile po)
elseif(MGS_EDITION MATCHES "^pop(-eu|-jp)?$")
    set(target PortableOpsPlusNative)
    set(profile pop)
else()
    message(FATAL_ERROR "MGS_EDITION must be po, po-eu, po-jp, pop, pop-eu or pop-jp, not '${MGS_EDITION}'")
endif()

# Each edition's directory holds its own generated/ corpus; the releases of one
# game share their profile source; common/ is shared MGS code. Stage code is
# built from function templates every edition of both games shares
# (profiles/templates/, scripts/add-modules.py).
set(MGS_ENGINE_TEMPLATES "" CACHE PATH "Experimental engine registries (<edition>/generated_registry.cpp) and shared pool/ directory")
if(MGS_ENGINE_TEMPLATES)
    set(engine_options ENGINE_REGISTRY "${MGS_ENGINE_TEMPLATES}/${MGS_EDITION}/generated_registry.cpp"
        ENGINE_TEMPLATE_DIR "${MGS_ENGINE_TEMPLATES}/pool")
endif()
if(profile STREQUAL "pop")
    set(icon_key popn)
else()
    set(icon_key pon)
endif()
set(icon_dir "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons")
portablekit_add_game(${target}
    WINDOW_ICON "${icon_dir}/${icon_key}.png"
    ${engine_options}
    PROFILE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/profiles/${MGS_EDITION}"
    TEMPLATE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/profiles/templates"
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/profiles/${profile}/host/${profile}_profile.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/common/host/voice_banks.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/server/mpo_server.c")
# PortableKit discovers Android overlays by the libovl prefix. PO's
# generated module directories start with mod, unlike the kit's ovl names.
if(PORTABLEKIT_ANDROID_APP)
    get_property(game_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(module IN LISTS game_targets)
        if(module MATCHES "^overlay_mod")
            set_target_properties(${module} PROPERTIES PREFIX "libovl_")
        endif()
    endforeach()
endif()
if(WIN32)
    enable_language(RC)
    set(icon_file "${icon_dir}/${icon_key}.ico")
    configure_file(packaging/windows/icon.rc.in game_icon.rc @ONLY)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/game_icon.rc" PROPERTIES OBJECT_DEPENDS "${icon_file}")
    target_sources(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/game_icon.rc")
endif()
target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/common/host")
# Local Cyber-Survival (common/host/cyber_local.hpp) runs the server inside the game.
target_compile_definitions(${target} PRIVATE MPO_SERVER_EMBEDDED)
if(MGS_EDITION MATCHES "-(eu|jp)$")
    string(TOUPPER "${CMAKE_MATCH_1}" region)
    target_compile_definitions(${target} PRIVATE MGS_REGION_${region})
endif()

# The online server (server/): one C file with no dependencies, shipped beside
# Portable Ops+.
add_executable(mpo-server server/mpo_server.c)
set_target_properties(mpo-server PROPERTIES C_STANDARD 99 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(WIN32)
    target_link_libraries(mpo-server PRIVATE ws2_32)
    if(profile STREQUAL "pop")
        target_sources(mpo-server PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/game_icon.rc")
    endif()
endif()

option(MGS_ANDROID_LAUNCHER "Build the three-region Android entry point" OFF)
if(PORTABLEKIT_ANDROID_APP AND MGS_ANDROID_LAUNCHER)
    set_property(SOURCE "profiles/${profile}/host/${profile}_profile.cpp" APPEND PROPERTY
        COMPILE_DEFINITIONS MGS_ANDROID_MULTI_REGION)
endif()
if(PORTABLEKIT_ANDROID_APP AND MGS_ANDROID_LAUNCHER AND MGS_EDITION STREQUAL profile)
    find_package(SDL3 REQUIRED)
    add_library(android_launcher SHARED packaging/android/launcher.cpp portablekit/src/sha256.cpp)
    foreach(region IN ITEMS us eu jp)
        set(profile_dir "${CMAKE_CURRENT_SOURCE_DIR}/profiles/${MGS_EDITION}")
        if(NOT region STREQUAL "us")
            string(APPEND profile_dir "-${region}")
        endif()
        set(registry "${profile_dir}/generated/generated_registry.cpp")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${registry}")
        file(STRINGS "${registry}" source_hash REGEX "generated_corpus_source_sha256.*return")
        string(REGEX MATCH "\"([0-9a-f]+)\"" match "${source_hash}")
        set(hash "${CMAKE_MATCH_1}")
        string(LENGTH "${hash}" length)
        if(NOT length EQUAL 64)
            message(FATAL_ERROR "Missing executable hash in ${registry}")
        endif()
        string(TOUPPER "${region}" upper)
        target_compile_definitions(android_launcher PRIVATE PON_${upper}_SHA="${hash}")
    endforeach()
    target_compile_features(android_launcher PRIVATE cxx_std_20)
    target_include_directories(android_launcher PRIVATE portablekit/host portablekit/include)
    target_link_libraries(android_launcher PRIVATE SDL3::SDL3 dl)
    set_target_properties(android_launcher PROPERTIES CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON OUTPUT_NAME main LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/launcher")
endif()
