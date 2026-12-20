#include "runtime_state.h"
#include <RxDynamicModule.h>
#include <atomic>
#include <cstdio>
#include <pythonoda/oda/runtime.h>

namespace pythonoda::oda
{
namespace
{
// ODA 初始化修改进程级服务。把排他令牌放在 shared_ptr 的删除器中，覆盖服务对象的析构过程。
std::atomic_flag active = ATOMIC_FLAG_INIT;
} // namespace

detail::RuntimeState::RuntimeState()
{
    services.disableOutput(true);
    odInitialize(&services);
    // 在首次读图前选择建模器，避免同一数据库混用不同的几何实现。
    // 部分 SDK 只随附默认建模器，此时仍允许打开二维图纸。
    try
    {
        ::odrxDynamicLinker()->loadModule(OdSpaModelerModuleName, false);
    }
    catch (const OdError &)
    {
        std::fputs("ODA Spatial modeler unavailable, using SDK default\n", stderr);
    }
}

detail::RuntimeState::~RuntimeState()
{
    try
    {
        odUninitialize();
    }
    catch (...)
    {
        std::fputs("ODA shutdown failed\n", stderr);
    }
}

void detail::RuntimeState::checkThread() const
{
    if (owner != std::this_thread::get_id())
        throw std::logic_error("ODA access requires the owning thread");
}

Runtime::Runtime()
{
    if (active.test_and_set())
        throw std::logic_error("Only one ODA runtime may be active");

    detail::RuntimeState *state;
    try
    {
        state = detail::invokeSdk([] { return new detail::RuntimeState; });
    }
    catch (...)
    {
        active.clear();
        throw;
    }
    state_.reset(state,
                 [](detail::RuntimeState *value)
                 {
                     delete value;
                     active.clear();
                 });
}

Runtime::~Runtime() = default;
} // namespace pythonoda::oda
