#pragma once
#include "runtime_state.h"
#include <pythonoda/oda/drawing.h>
#include <pythonoda/storage/drawing_source.h>

namespace pythonoda::oda
{
struct Drawing::Impl
{
    // 成员按声明的逆序析构。数据库先关闭，再释放原件保护，最后归还进程运行时。
    std::shared_ptr<detail::RuntimeState> runtime;
    std::unique_ptr<storage::DrawingSource> source;
    QString workingPath;
    storage::DrawingFingerprint baseline{};
    OdDbDatabasePtr db;
    OdDb::DwgVersion version = OdDb::vAC32;
    bool grouping = false;
    bool pending = false;
    bool rejected = false;
    bool recoveryRequired = false;

    void check() const
    {
        runtime->checkThread();
        if (recoveryRequired)
            throw std::logic_error("Drawing must be reopened after failed rollback");
    }
};
} // namespace pythonoda::oda
