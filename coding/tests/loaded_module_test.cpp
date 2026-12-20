#include "../oda/loaded_module.h"
#include <gtest/gtest.h>

namespace pythonoda::diagnostics
{
TEST(LoadedModule, ChecksFileIdentityWithoutLoadingAnUnregisteredModule)
{
    std::wstring systemDirectory(32768, L'\0');
    const auto length = GetSystemDirectoryW(systemDirectory.data(), static_cast<UINT>(systemDirectory.size()));
    ASSERT_GT(length, 0u);
    ASSERT_LT(length, systemDirectory.size());
    systemDirectory.resize(length);

    const auto system = std::filesystem::path(systemDirectory);
    std::filesystem::path actual;
    EXPECT_EQ(checkLoadedModule(system / "kernel32.dll", actual), ModuleIdentity::Match);
    EXPECT_FALSE(actual.empty());
    EXPECT_EQ(checkLoadedModule(system / "missing-directory" / "kernel32.dll", actual), ModuleIdentity::UnexpectedFile);
    EXPECT_EQ(checkLoadedModule(system / "pythonoda-unregistered.dll", actual), ModuleIdentity::NotLoaded);
    EXPECT_TRUE(actual.empty());
}
} // namespace pythonoda::diagnostics
