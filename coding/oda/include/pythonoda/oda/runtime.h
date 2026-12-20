#pragma once

#include <memory>

// 跨内核的工程扩展名。私有格式不允许借用 DWG 扩展名。
#ifdef AGENT_OCCT
#define CAD_FILE_EXT ".agcad"
#else
#define CAD_FILE_EXT ".dwg"
#endif

namespace pythonoda::oda
{
class Drawing;

namespace detail
{
struct RuntimeState;
}

// 主线程创建并使用。运行时先于文档初始化，最后一份文档及其视图释放后才允许退出 SDK。
class Runtime final
{
public:
    Runtime();
    ~Runtime();
    Runtime(const Runtime &) = delete;
    Runtime &operator=(const Runtime &) = delete;

private:
    friend class Drawing;
    std::shared_ptr<detail::RuntimeState> state_;
};
} // namespace pythonoda::oda
