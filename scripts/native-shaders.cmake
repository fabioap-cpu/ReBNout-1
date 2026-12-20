# Stage an isolated source tree. The offline tool expects a relative path
# to Vertex.hlsl and embed.py writes materials.inc beside its inputs.
set(bank_root "${CMAKE_CURRENT_BINARY_DIR}/shader-bank")
set(bank_work "${bank_root}/tools/bo2/stages/output")
set(bank_source "${bank_root}/sdk/runtime/gpu")
set(gpu_source "${XBE_SDK_DIR}/runtime/gpu")
file(MAKE_DIRECTORY "${bank_work}" "${bank_source}/burnout/remaster")
foreach(input IN ITEMS shaders.cpp burnout/embed.py burnout/Vertex.hlsl
        burnout/Vehicle.hlsl burnout/Composite.hlsl burnout/Surface.hlsl
        burnout/RemasterSurface.hlsl burnout/RemasterVehicle.hlsl burnout/RemasterBody.hlsl
        burnout/remaster/Geometry.hlsl burnout/remaster/Sky.hlsl burnout/remaster/Frame.hlsl burnout/remaster/Asphalt.hlsl
        burnout/remaster/Reflectance.hlsl burnout/remaster/LocalLights.hlsl burnout/remaster/Lighting.hlsl burnout/remaster/Composition.hlsl
        burnout/remaster/Interface.hlsl burnout/remaster/Fragment.hlsl burnout/remaster/Output.hlsl
        burnout/remaster/ShadowVertex.hlsl burnout/remaster/ShadowCutout.hlsl)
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
add_custom_command(OUTPUT "${bank_work}/bo2_dxbc.inc" "${bank_work}/remaster_frame.inc"
                          "${bank_work}/remaster_shadow.inc"
    COMMAND $<TARGET_FILE:bo2_expand>
    COMMAND "${CMAKE_COMMAND}" -E copy candidate.inc bo2_dxbc.inc
    WORKING_DIRECTORY "${bank_work}"
    DEPENDS bo2_expand "${bank_source}/burnout/Vertex.hlsl" "${bank_source}/burnout/RemasterBody.hlsl"
            "${bank_source}/burnout/RemasterVehicle.hlsl" "${bank_source}/burnout/RemasterSurface.hlsl"
            "${bank_source}/burnout/remaster/Interface.hlsl" "${bank_source}/burnout/remaster/Fragment.hlsl"
            "${bank_source}/burnout/remaster/Output.hlsl" "${bank_source}/burnout/remaster/Geometry.hlsl"
            "${bank_source}/burnout/remaster/Sky.hlsl"
            "${bank_source}/burnout/remaster/Frame.hlsl" "${bank_source}/burnout/remaster/Asphalt.hlsl"
            "${bank_source}/burnout/remaster/LocalLights.hlsl"
            "${bank_source}/burnout/remaster/Reflectance.hlsl" "${bank_source}/burnout/remaster/Lighting.hlsl"
            "${bank_source}/burnout/remaster/Composition.hlsl"
            "${bank_source}/burnout/remaster/ShadowVertex.hlsl" "${bank_source}/burnout/remaster/ShadowCutout.hlsl"
    VERBATIM)
add_custom_target(bo2_bank DEPENDS "${bank_work}/bo2_dxbc.inc" "${bank_work}/remaster_frame.inc"
                                   "${bank_work}/remaster_shadow.inc")
add_dependencies(Burnout2 bo2_bank)
target_sources(Burnout2 PRIVATE "${gpu_source}/burnout/remaster/Materials.cpp"
                               "${gpu_source}/burnout/remaster/Lighting.cpp"
                               "${gpu_source}/burnout/remaster/LocalLights.cpp"
                               "${gpu_source}/burnout/remaster/ShadowMap.cpp"
                               "${gpu_source}/burnout/remaster/ReflectionProbe.cpp"
                               "${gpu_source}/burnout/remaster/Renderer.cpp"
                               "${gpu_source}/burnout/remaster/Hud.cpp")
target_link_libraries(Burnout2 PRIVATE d2d1 windowscodecs ole32)
target_link_options(Burnout2 PRIVATE "-Wl,/pdbaltpath:Burnout2.pdb")
get_target_property(host_files Burnout2 SOURCES)
list(REMOVE_ITEM host_files "${gpu_source}/shaders.cpp")
set_property(TARGET Burnout2 PROPERTY SOURCES ${host_files} "${bank_source}/shaders.cpp")
target_include_directories(Burnout2 PRIVATE "${bank_work}")
target_compile_definitions(Burnout2 PRIVATE BO2_LOCAL_STAGES)
