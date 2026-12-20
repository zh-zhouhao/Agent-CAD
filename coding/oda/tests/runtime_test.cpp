#include <gtest/gtest.h>
#include <pythonoda/oda/runtime.h>

namespace pythonoda::oda
{
TEST(OdaRuntime, SupportsCleanRestartAndRejectsDuplicateInitialization)
{
    for (int i = 0; i < 2; ++i)
    {
        Runtime runtime;
        EXPECT_THROW((void)Runtime{}, std::logic_error);
    }
}
} // namespace pythonoda::oda
