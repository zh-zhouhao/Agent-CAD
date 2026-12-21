add_executable(dwg_audit main.cpp)
target_link_libraries(dwg_audit PRIVATE Agent-CAD::Storage)
set_target_properties(dwg_audit PROPERTIES FOLDER "Agent-CAD/Tools")
if(BUILD_TESTING)
    add_test(NAME Tools.DwgAudit COMMAND "${PWSH_EXECUTABLE}" -NoProfile
        -File "${CMAKE_CURRENT_SOURCE_DIR}/audit_test.ps1"
        -Tool "$<TARGET_FILE:dwg_audit>" -WorkDir "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(Tools.DwgAudit PROPERTIES LABELS "tools")
endif()
