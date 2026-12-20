#pragma once

// ODA 要求此头先于全部 SDK 头文件。保留空行，防止格式化时改变包含顺序。
#include <OdaCommon.h>

#include <DbDatabase.h>
#include <ExHostAppServices.h>
#include <ExSystemServices.h>
#include <ExUndoController.h>
#include <RxObjectImpl.h>
#include <StaticRxObject.h>

#include <QString>
#include <stdexcept>
#include <thread>

namespace pythonoda::oda::detail
{
// 所有 SDK 入口统一转换错误。离开适配层后异常和返回值都不持有 ODA 对象。
template <class Operation> decltype(auto) invokeSdk(Operation operation)
{
    try
    {
        return operation();
    }
    catch (const OdError &error)
    {
        throw std::runtime_error("ODA " + std::to_string(static_cast<int>(error.code())) + " " +
                                 QString::fromWCharArray(static_cast<const wchar_t *>(error.description())).toStdString());
    }
}

class HostServices : public ExSystemServices, public ExHostAppServices
{
public:
    ODRX_USING_HEAP_OPERATORS(ExSystemServices);

    OdDbUndoControllerPtr newUndoController() override
    {
        return OdRxObjectImpl<ExUndoController>::createObject();
    }
};

struct RuntimeState final
{
    RuntimeState();
    ~RuntimeState();
    void checkThread() const;
    OdStaticRxObject<HostServices> services;
    const std::thread::id owner = std::this_thread::get_id();
};
} // namespace pythonoda::oda::detail
