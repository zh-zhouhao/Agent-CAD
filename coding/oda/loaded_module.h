#pragma once

#include <Windows.h>
#include <filesystem>
#include <string>

namespace pythonoda::diagnostics
{
enum class ModuleIdentity
{
    Match,
    NotLoaded,
    UnknownPath,
    UnexpectedFile
};

// Windows 优先查找程序目录，仅修改 PATH 仍可能命中同名的另一版 DLL。
// 比较文件身份，允许大小写或长短路径不同。检查只读，不主动加载任何模块。
inline ModuleIdentity checkLoadedModule(const std::filesystem::path &expected, std::filesystem::path &actual)
{
    actual.clear();
    const auto module = GetModuleHandleW(expected.filename().c_str());
    if (!module)
        return ModuleIdentity::NotLoaded;

    std::wstring loaded(32768, L'\0');
    const auto length = GetModuleFileNameW(module, loaded.data(), static_cast<DWORD>(loaded.size()));
    if (!length || length >= loaded.size())
        return ModuleIdentity::UnknownPath;

    loaded.resize(length);
    actual = loaded;
    std::error_code error;
    return std::filesystem::equivalent(expected, actual, error) ? ModuleIdentity::Match : ModuleIdentity::UnexpectedFile;
}
} // namespace pythonoda::diagnostics
