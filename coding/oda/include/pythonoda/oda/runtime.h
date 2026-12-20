#pragma once

#include <memory>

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
