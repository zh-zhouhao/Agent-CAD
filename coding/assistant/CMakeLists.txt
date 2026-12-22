find_package(Qt5Network CONFIG REQUIRED)

# 协议层只依赖 Qt Core / Network，不持有工程文档、脚本引擎或窗口指针。
add_library(cad_assistant STATIC
    include/agentcad/assistant/chat_client.h
    include/agentcad/assistant/agent_protocol.h
    include/agentcad/assistant/agent_runtime.h
    include/agentcad/assistant/knowledge.h
    include/agentcad/assistant/tool_registry.h

    chat_client.cpp
    agent_protocol.cpp
    agent_runtime.cpp
    knowledge.cpp
    tool_registry.cpp
)
add_library(Agent-CAD::Assistant ALIAS cad_assistant)

target_include_directories(cad_assistant PUBLIC include)
target_compile_definitions(cad_assistant PRIVATE CAD_PRODUCT_NAME="${PROJECT_NAME}")
target_link_libraries(cad_assistant
    PUBLIC
        Qt5::Core
    PRIVATE
        Qt5::Network
)
set_target_properties(cad_assistant PROPERTIES FOLDER "Agent-CAD/Assistant")
