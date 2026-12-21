add_executable(project_audit main.cpp)
target_link_libraries(project_audit PRIVATE Agent-CAD::Storage)
set_target_properties(project_audit PROPERTIES FOLDER "Agent-CAD/Tools")

if(BUILD_TESTING)
    # 通过命令行运行审计工具，测试文件只写入构建目录。
    add_test(
        NAME Tools.ProjectAudit
        COMMAND "${PWSH_EXECUTABLE}" -NoProfile
            -File "${CMAKE_CURRENT_SOURCE_DIR}/audit_test.ps1"
            -Tool "$<TARGET_FILE:project_audit>"
            -WorkDir "${CMAKE_CURRENT_BINARY_DIR}"
    )
    set_tests_properties(Tools.ProjectAudit PROPERTIES LABELS "tools")
endif()
