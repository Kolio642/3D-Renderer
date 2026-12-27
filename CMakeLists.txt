cmake_minimum_required(VERSION 3.24)
project(3DRenderer LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL3 REQUIRED CONFIG)
find_package(glm REQUIRED)

# ── ImGui sources ──────────────────────────────────────────────
if(EXISTS "${CMAKE_SOURCE_DIR}/vendor/imgui/imgui.cpp")
    set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/vendor/imgui")
else()
    include(FetchContent)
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

target_link_libraries(${PROJECT_NAME} PRIVATE SDL3::SDL3 glm::glm)

# Copy shaders next to the executable so "shaders/triangle.msl" resolves at runtime
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/shaders
        $<TARGET_FILE_DIR:${PROJECT_NAME}>/shaders
)
