#include <OdaCommon.h>
#include <DbDatabase.h>
#include <cstdio>

// 强制链接器解析数据库类的导出符号，而非仅验证两个头文件可被包含。
// 此时 SDK 还没有启动，不得调用 desc()，也不访问任何图纸。
int main()
{
    auto volatile descriptor = &OdDbDatabase::desc;
    if (descriptor == nullptr)
        return 1;

    std::puts("Database symbol resolved. SDK initialization and DWG round-trip are separate checks.");
    return 0;
}
