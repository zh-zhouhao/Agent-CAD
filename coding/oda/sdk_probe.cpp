#include <OdaCommon.h>

#include <DbDatabase.h>

#include "loaded_module.h"
#include <cstdio>
#include <cwchar>

// 强制链接器解析数据库类的导出符号。SDK 尚未初始化，不调用 desc() 或打开图纸。
int wmain(int argc, wchar_t **argv)
{
    auto volatile descriptor = &OdDbDatabase::desc;
    if (descriptor == nullptr || argc != 2)
        return 1;

    std::filesystem::path actual;
    const auto result = pythonoda::diagnostics::checkLoadedModule(argv[1], actual);
    if (result != pythonoda::diagnostics::ModuleIdentity::Match)
    {
        std::fwprintf(stderr, L"DLL check failed (%d). Expected %ls, loaded %ls\n", static_cast<int>(result), argv[1], actual.c_str());
        return 2;
    }
    std::puts("Database symbol and DLL identity verified. SDK initialization and DWG round-trip are separate checks.");
    return 0;
}
