# Apple mobile cannot load downloaded native plugins. Build reviewed game support into the executable.
file(GLOB_RECURSE UNBOUND_BUILTIN_ML_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/builtin/missinglink/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/builtin/missinglink/*.cpp")
add_library(unbound_builtin_missinglink OBJECT ${UNBOUND_BUILTIN_ML_SOURCES})
target_include_directories(unbound_builtin_missinglink PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    "${CMAKE_SOURCE_DIR}/libultraship/include")
target_compile_definitions(unbound_builtin_missinglink PRIVATE
    UNBOUND_BUILTIN_MISSINGLINK=1 F3DEX_GBI_2 NOMINMAX UNBOUND_MOD GBI_S32_VTX=1 GBI_FLOAT_MTX=1 CONTROLLERBUTTONS_T=uint32_t
    ModSetApi=UnboundMissingLink_SetApi ModGetRequirements=UnboundMissingLink_GetRequirements
    ModInit=UnboundMissingLink_Init)
target_compile_options(unbound_builtin_missinglink PRIVATE
    $<$<COMPILE_LANGUAGE:C>:-Wno-int-conversion>
    $<$<COMPILE_LANGUAGE:C>:-Wno-incompatible-function-pointer-types>)
target_link_libraries(soh PRIVATE unbound_builtin_missinglink)
target_compile_definitions(soh PRIVATE UNBOUND_BUILTIN_MISSINGLINK=1)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(UNBOUND_ML_SUPPORT "${CMAKE_CURRENT_BINARY_DIR}/Unbound-MissingLink-Support.o2r")
add_custom_command(OUTPUT "${UNBOUND_ML_SUPPORT}"
    COMMAND Python3::Interpreter "${CMAKE_SOURCE_DIR}/tools/apple/pack_builtin_support.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/builtin/missinglink/manifest.json" "${UNBOUND_ML_SUPPORT}"
        "${CMAKE_SOURCE_DIR}/Android/native-support/missinglink.o2r"
    DEPENDS "${CMAKE_SOURCE_DIR}/tools/apple/pack_builtin_support.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/builtin/missinglink/manifest.json"
        "${CMAKE_SOURCE_DIR}/Android/native-support/missinglink.o2r"
    VERBATIM)
add_custom_target(unbound_ml_support DEPENDS "${UNBOUND_ML_SUPPORT}")
add_dependencies(soh unbound_ml_support)
add_custom_command(TARGET soh POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${UNBOUND_ML_SUPPORT}"
        "$<TARGET_FILE_DIR:soh>/Unbound-MissingLink-Support.o2r")

# These exact data-only packs are shared with the approved Android beta.
file(GLOB UNBOUND_MANAGED_PACKS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/compatibility/mods/*.o2r")
list(APPEND UNBOUND_MANAGED_PACKS
    "${CMAKE_CURRENT_SOURCE_DIR}/compatibility/.bundled-mods/installed.tsv"
    "${CMAKE_CURRENT_SOURCE_DIR}/compatibility/provenance.json")
foreach(pack IN LISTS UNBOUND_MANAGED_PACKS)
    file(RELATIVE_PATH pack_relative "${CMAKE_CURRENT_SOURCE_DIR}/compatibility" "${pack}")
    get_filename_component(pack_directory "${pack_relative}" DIRECTORY)
    set_source_files_properties("${pack}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources/ManagedSupport/${pack_directory}")
    target_sources(soh PRIVATE "${pack}")
endforeach()
