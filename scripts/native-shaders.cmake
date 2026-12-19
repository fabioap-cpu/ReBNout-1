# Stage an isolated source tree. The offline tool expects a relative path
# to Vertex.hlsl and embed.py writes materials.inc beside its inputs.
set(bank_root "${CMAKE_CURRENT_BINARY_DIR}/shader-bank")
set(bank_work "${bank_root}/tools/bo2/stages/output")
set(bank_source "${bank_root}/sdk/runtime/gpu")
set(gpu_source "${XBE_SDK_DIR}/runtime/gpu")
file(MAKE_DIRECTORY "${bank_work}" "${bank_source}/burnout")
foreach(input IN ITEMS shaders.cpp burnout/embed.py burnout/Vertex.hlsl
        burnout/Vehicle.hlsl burnout/Composite.hlsl burnout/Surface.hlsl)
    configure_file("${gpu_source}/${input}" "${bank_source}/${input}" COPYONLY)
endforeach()
add_custom_command(OUTPUT "${bank_source}/burnout/materials.inc"
    COMMAND "${Python3_EXECUTABLE}" "${bank_source}/burnout/embed.py"
    DEPENDS "${bank_source}/burnout/embed.py" "${bank_source}/burnout/Vehicle.hlsl"
            "${bank_source}/burnout/Composite.hlsl" "${bank_source}/burnout/Surface.hlsl"
    VERBATIM)
add_custom_target(bo2_materials DEPENDS "${bank_source}/burnout/materials.inc")
add_executable(bo2_expand "${gpu_source}/burnout/expand.cpp" "${bank_source}/shaders.cpp")
target_include_directories(bo2_expand PRIVATE "${XBE_SDK_DIR}/runtime")
target_link_libraries(bo2_expand PRIVATE d3dcompiler)
add_dependencies(bo2_expand bo2_materials)
add_custom_command(OUTPUT "${bank_work}/bo2_dxbc.inc"
    COMMAND $<TARGET_FILE:bo2_expand>
    COMMAND "${CMAKE_COMMAND}" -E copy candidate.inc bo2_dxbc.inc
    WORKING_DIRECTORY "${bank_work}"
    DEPENDS bo2_expand "${bank_source}/burnout/Vertex.hlsl"
    VERBATIM)
add_custom_target(bo2_bank DEPENDS "${bank_work}/bo2_dxbc.inc")
add_dependencies(Burnout2 bo2_bank)
get_target_property(host_files Burnout2 SOURCES)
list(REMOVE_ITEM host_files "${gpu_source}/shaders.cpp")
set_property(TARGET Burnout2 PROPERTY SOURCES ${host_files} "${bank_source}/shaders.cpp")
target_include_directories(Burnout2 PRIVATE "${bank_work}")
target_compile_definitions(Burnout2 PRIVATE BO2_LOCAL_STAGES)
