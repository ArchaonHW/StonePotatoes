# Rendering library - Vulkan 2D/3D slice + ImGui (OpenGL fallback without Vulkan)
# 渲染庫 — Vulkan 2D／3D 切片 + ImGui（無 Vulkan 時使用 OpenGL 後備）
add_library(StonePotatoesRendering STATIC
    Renderer.cpp
    Renderer2D.cpp
    SpriteAnimation2D.cpp
    Renderer3D.cpp
    PBRLighting.cpp
    VulkanPresentationSmoke.cpp
    stub.cpp
)
target_include_directories(StonePotatoesRendering PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
    ${glm_SOURCE_DIR}
)
target_link_libraries(StonePotatoesRendering PUBLIC
    StonePotatoesCore
    StonePotatoesECS
    StonePotatoesGPU
    glfw
    imgui
)
if(Vulkan_FOUND)
    if(Vulkan_GLSLC_EXECUTABLE)
        set(SP_RENDERING_SHADER_DIR "${CMAKE_BINARY_DIR}/shaders")
        set(_sp_mesh_shader_outputs)
        foreach(_sp_mesh_stage IN ITEMS vert frag)
            set(_sp_mesh_source
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/indexed_mesh.${_sp_mesh_stage}")
            set(_sp_mesh_output
                "${SP_RENDERING_SHADER_DIR}/indexed_mesh.${_sp_mesh_stage}.spv")
            add_custom_command(
                OUTPUT "${_sp_mesh_output}"
                COMMAND ${CMAKE_COMMAND} -E make_directory
                    "${SP_RENDERING_SHADER_DIR}"
                COMMAND ${Vulkan_GLSLC_EXECUTABLE} -O "${_sp_mesh_source}"
                    -o "${_sp_mesh_output}"
                DEPENDS "${_sp_mesh_source}"
                COMMENT "glslc indexed_mesh.${_sp_mesh_stage}"
                VERBATIM
            )
            list(APPEND _sp_mesh_shader_outputs "${_sp_mesh_output}")
        endforeach()
        add_custom_target(StonePotatoesRenderingShaders
            DEPENDS ${_sp_mesh_shader_outputs})
        add_dependencies(StonePotatoesRendering StonePotatoesRenderingShaders)
        target_compile_definitions(StonePotatoesRendering PRIVATE
            SP_RENDERING_MESH_SHADERS=1
            SP_RENDERING_SHADER_DIR="${SP_RENDERING_SHADER_DIR}")
    else()
        message(STATUS
            "glslc not found — Vulkan indexed meshes use the CPU triangle fallback")
    endif()
    add_executable(StonePotatoesVulkanPresentationSmoke
        ${PROJECT_SOURCE_DIR}/examples/vulkan_presentation_smoke.cpp)
    target_link_libraries(StonePotatoesVulkanPresentationSmoke
        PRIVATE StonePotatoesRendering)

    add_executable(StonePotatoesVulkanComputeRendererDemo
        ${PROJECT_SOURCE_DIR}/examples/vulkan_compute_renderer_demo.cpp)
    target_include_directories(StonePotatoesVulkanComputeRendererDemo
        PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(StonePotatoesVulkanComputeRendererDemo
        PRIVATE StonePotatoesRendering StonePotatoesPlatform)
endif()
if(NOT Vulkan_FOUND)
    if(WIN32)
        target_link_libraries(StonePotatoesRendering PUBLIC opengl32)
    else()
        find_package(OpenGL REQUIRED)
        target_link_libraries(StonePotatoesRendering PUBLIC OpenGL::GL)
    endif()
endif()
