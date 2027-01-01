# PGB02: GPU計算のコンパイル済みShader。RavenPhysicsGPU.cmakeから、必要なときだけ読み込む。
# 変換する対象の一覧は、このファイルだけに置く。名前はGPUPhysicsShader.cppが読むファイル名と対応する。
set(RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/raven-physics-shaders" CACHE PATH
    "Output directory of the compiled GPU physics shaders")
set(raven_physics_shader_source_directory "${raven_include_root}/Raven/Assets/Shaders")
set(raven_physics_shader_script "${CMAKE_CURRENT_LIST_DIR}/RavenPhysicsGPUShaderSnapshot.cmake")
set(raven_physics_shader_list "${CMAKE_CURRENT_LIST_FILE}")
set(raven_physics_spirv_outputs)
set(raven_physics_dxil_outputs)

if(RAVEN_PHYSICS_BUILD_VULKAN_SHADERS)
    find_program(RAVEN_PHYSICS_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin" REQUIRED)
endif()
if(RAVEN_PHYSICS_BUILD_DX12_SHADERS)
    # Windows SDKにも含まれる。環境変数の名前に括弧があるため、変数を通して参照する。
    set(program_files_variable "ProgramFiles(x86)")
    find_program(RAVEN_PHYSICS_DXC dxc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin"
        "$ENV{${program_files_variable}}/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64" REQUIRED)
endif()

# 1つのバイナリと、変換に使ったソースの写し（.source）を作る。写しは、読み込み時に古いバイナリを見分けるために使う。
function(raven_physics_add_shader_binary output source includes)
    list(TRANSFORM includes PREPEND "${raven_physics_shader_source_directory}/" OUTPUT_VARIABLE include_paths)
    set(inputs "${raven_physics_shader_source_directory}/${source}" ${include_paths})
    add_custom_command(
        OUTPUT "${output}" "${output}.source"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}"
        COMMAND ${ARGN}
        COMMAND "${CMAKE_COMMAND}" "-DOUTPUT=${output}.source" "-DINPUTS=${inputs}" -P "${raven_physics_shader_script}"
        DEPENDS ${inputs} "${raven_physics_shader_list}" "${raven_physics_shader_script}"
        COMMENT "Compiling GPU physics shader ${output}"
        VERBATIM
    )
endfunction()

# raven_physics_shader(<名前> <拡張子を除くソース> [HLSL] [INCLUDES ...] [DEFINES ...])
function(raven_physics_shader name source)
    cmake_parse_arguments(PARSE_ARGV 2 shader "HLSL" "" "INCLUDES;DEFINES")
    list(TRANSFORM shader_DEFINES PREPEND "-D")
    if(RAVEN_PHYSICS_BUILD_VULKAN_SHADERS)
        set(output "${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}/${name}.spv")
        raven_physics_add_shader_binary("${output}" "${source}.comp" "${shader_INCLUDES}"
            "${RAVEN_PHYSICS_GLSLC}" --target-env=vulkan1.0 -Werror -fshader-stage=compute -DRAVEN_VULKAN=1 ${shader_DEFINES}
            "${raven_physics_shader_source_directory}/${source}.comp" -o "${output}")
        set(raven_physics_spirv_outputs ${raven_physics_spirv_outputs} "${output}" PARENT_SCOPE)
    endif()
    if(RAVEN_PHYSICS_BUILD_DX12_SHADERS AND shader_HLSL)
        set(output "${RAVEN_PHYSICS_GPU_SHADER_BINARY_DIRECTORY}/${name}.dxil")
        raven_physics_add_shader_binary("${output}" "${source}.hlsl" "${shader_INCLUDES}"
            "${RAVEN_PHYSICS_DXC}" -nologo -WX -T cs_6_0 -E CSMain -Gis ${shader_DEFINES}
            "${raven_physics_shader_source_directory}/${source}.hlsl" -Fo "${output}")
        set(raven_physics_dxil_outputs ${raven_physics_dxil_outputs} "${output}" PARENT_SCOPE)
    endif()
endfunction()

raven_physics_shader(DenseSDF DenseSDF HLSL INCLUDES DenseSDF.inc)
raven_physics_shader(SparseSDF SparseSDF HLSL INCLUDES DenseSDF.inc SparseSDF.inc)
raven_physics_shader(GridPoisson Compute/GridPoisson HLSL)
raven_physics_shader(Reduction Compute/Reduction HLSL)
raven_physics_shader(AMRDiffusion1D Compute/AMRDiffusion1D HLSL)
raven_physics_shader(GridFluidVelocity GPUGridFluid HLSL DEFINES RAVEN_GRID)
raven_physics_shader(GridFluidParticles GPUGridFluid HLSL)
foreach(stage Clear Build Density Force Integrate CFLBegin CFLReduce CFLChoose)
    string(TOUPPER "${stage}" stage_define)
    string(REPLACE "CFL" "CFL_" stage_define "${stage_define}")
    raven_physics_shader(SPHAdaptive${stage} GPUSPH HLSL DEFINES RAVEN_SPH_ADAPTIVE RAVEN_SPH_${stage_define})
    if(NOT stage MATCHES "^CFL")
        raven_physics_shader(SPHFixed${stage} GPUSPH HLSL DEFINES RAVEN_SPH_${stage_define})
    endif()
endforeach()

if(RAVEN_PHYSICS_BUILD_VULKAN_SHADERS)
    add_custom_target(RavenPhysicsGPUShadersVulkan ALL DEPENDS ${raven_physics_spirv_outputs})
endif()
if(RAVEN_PHYSICS_BUILD_DX12_SHADERS)
    add_custom_target(RavenPhysicsGPUShadersDX12 ALL DEPENDS ${raven_physics_dxil_outputs})
endif()
