cmake_minimum_required(VERSION 3.24)
project(3DRenderer LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

# Prefer system-installed SDL3 & GLM (e.g., Homebrew / distro packages); otherwise fetch lightweight archives (~20 MB total)
find_package(SDL3 QUIET CONFIG)
if(NOT TARGET SDL3::SDL3)
    message(STATUS "System SDL3 not found; fetching SDL3 3.4.22 via FetchContent...")
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        SDL3
        URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(SDL3)
endif()

find_package(glm QUIET)
if(NOT TARGET glm::glm)
    message(STATUS "System GLM not found; fetching GLM 1.0.3 via FetchContent...")
    set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
    set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        glm
        URL https://github.com/g-truc/glm/archive/refs/tags/1.0.3.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(glm)
endif()

# ── ImGui sources ──────────────────────────────────────────────
if(EXISTS "${CMAKE_SOURCE_DIR}/vendor/imgui/imgui.cpp")
    set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/vendor/imgui")
else()
    FetchContent_Declare(
        imgui
        URL https://github.com/ocornut/imgui/archive/667c01946451f71f7852aeda8acbdf41d1b9f36a.tar.gz
        URL_HASH SHA256=2dffb831ddd6034a7c62759e37be954da0c2db923fba793726cf234475c9d933
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(imgui)
    set(IMGUI_DIR "${imgui_SOURCE_DIR}")
endif()
set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdlgpu3.cpp
)

add_executable(${PROJECT_NAME}
    main.cpp
    RenderApp.cpp
    GPUContext.cpp
    MeshLoader.cpp
    SceneData.cpp
    ShaderManager.cpp
    ${IMGUI_SOURCES}
    BVH.cpp
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    $<$<PLATFORM_ID:Windows>:NOMINMAX WIN32_LEAN_AND_MEAN>
)

target_link_libraries(${PROJECT_NAME} PRIVATE SDL3::SDL3 glm::glm)

# Recompile Vulkan SPIR-V binaries automatically when GLSL sources change (if glslangValidator is present);
# precompiled shaders/spv/*.spv remain checked in so machines without glslangValidator still build out of the box.
find_program(GLSLANG_VALIDATOR glslangValidator)
if(GLSLANG_VALIDATOR)
    set(GLSL_SHADER_SOURCES
        triangle.vert
        triangle.frag
        blit.vert
        blit.frag
        raytrace.comp
    )
    set(SPV_OUTPUTS "")
    foreach(SHADER_FILE IN LISTS GLSL_SHADER_SOURCES)
        set(IN_SHADER "${CMAKE_SOURCE_DIR}/shaders/glsl/${SHADER_FILE}")
        set(OUT_SPV "${CMAKE_SOURCE_DIR}/shaders/spv/${SHADER_FILE}.spv")
        add_custom_command(
            OUTPUT "${OUT_SPV}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_SOURCE_DIR}/shaders/spv"
            COMMAND "${GLSLANG_VALIDATOR}" -V --target-env vulkan1.0 -o "${OUT_SPV}" "${IN_SHADER}"
            DEPENDS "${IN_SHADER}"
            COMMENT "Compiling SPIR-V shader ${SHADER_FILE}"
            VERBATIM
        )
        list(APPEND SPV_OUTPUTS "${OUT_SPV}")
    endforeach()
    add_custom_target(compile_spirv_shaders DEPENDS ${SPV_OUTPUTS})
    add_dependencies(${PROJECT_NAME} compile_spirv_shaders)
endif()

# Copy shaders (and runtime DLLs on Windows) next to the executable so relative shader paths resolve
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/shaders
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/shaders
)

if(WIN32)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E
            $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:${PROJECT_NAME}>>,copy_if_different,true>
            $<TARGET_RUNTIME_DLLS:${PROJECT_NAME}>
            $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:${PROJECT_NAME}>>,$<TARGET_FILE_DIR:${PROJECT_NAME}>,>
        COMMAND_EXPAND_LISTS
    )
endif()
