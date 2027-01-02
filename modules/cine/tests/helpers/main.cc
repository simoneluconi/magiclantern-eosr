/* The main() of all tests in C++. Each case runs in a process of its own: our sources keep some answers until the camera is switched off, so each case is a
 * camera that was just switched on. Prints only what fails, and one line at the end. */
#include <gmock/gmock.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <string>
#include <vector>

namespace {
struct OnlyFailures : testing::EmptyTestEventListener {
    void OnTestPartResult(const testing::TestPartResult &r) override
    {
        if (r.failed()) printf("FAIL %s:%d %s\n", r.file_name() ? r.file_name() : "?", r.line_number(), r.message());
    }
    void OnTestEnd(const testing::TestInfo &t) override { if (t.result()->Failed()) printf("  in %s.%s\n", t.test_suite_name(), t.name()); }
};
}

int main(int count, char **words)
{
    const std::string path = words[0], name = path.substr(path.rfind('/') + 1);
    testing::InitGoogleMock(&count, words);
    testing::TestEventListeners &listeners = testing::UnitTest::GetInstance()->listeners();
    delete listeners.Release(listeners.default_result_printer());
    listeners.Append(new OnlyFailures);
    if (testing::GTEST_FLAG(filter) != "*")     /* --gtest_filter=Suite.Case: here, so that a debugger can follow it */
        return RUN_ALL_TESTS();
    std::vector<std::string> cases;
    const testing::UnitTest &all = *testing::UnitTest::GetInstance();
    for (int i = 0; i < all.total_test_suite_count(); i++)
        for (int k = 0; k < all.GetTestSuite(i)->total_test_count(); k++)
            cases.push_back(std::string(all.GetTestSuite(i)->name()) + "." + all.GetTestSuite(i)->GetTestInfo(k)->name());
    int failures = cases.empty();
    for (const std::string &one : cases) {
        fflush(stdout);
        const pid_t child = fork();
        if (!child) {
            testing::GTEST_FLAG(filter) = one;
            exit(RUN_ALL_TESTS());
        }
        int status = 1;
        if (child < 0 || waitpid(child, &status, 0) != child || status) {
            failures++;
            if (WIFSIGNALED(status)) printf("FAIL %s ended with signal %d\n", one.c_str(), WTERMSIG(status));
        }
    }
    printf("%s: %zu cases, %d failures\n", name.c_str(), cases.size(), failures);
    return failures != 0;
}