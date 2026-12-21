find_package(Qt5Network CONFIG REQUIRED)
# 协议层只依赖 Qt Core / Network，不持有 DWG、脚本引擎或窗口指针。
add_library(cad_assistant STATIC chat_client.cpp agent_protocol.cpp knowledge.cpp include/pythonoda/assistant/knowledge.h
    include/pythonoda/assistant/chat_client.h include/pythonoda/assistant/agent_protocol.h)
add_library(Agent-CAD::Assistant ALIAS cad_assistant)
target_include_directories(cad_assistant PUBLIC include)
target_compile_definitions(cad_assistant PRIVATE CAD_PRODUCT_NAME="${PROJECT_NAME}")
target_link_libraries(cad_assistant PUBLIC Qt5::Core PRIVATE Qt5::Network)
set_target_properties(cad_assistant PROPERTIES FOLDER "Agent-CAD/Assistant")
