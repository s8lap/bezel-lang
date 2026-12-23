// fix #11091 (§30.14, v0.369): "Mutually-recursive `owned` references among
// sendable classes are admitted; the property is evaluated coinductively
// (assume the types under test sendable, then check the rules)". The compiler
// took a class off the list of types under test once it had been checked, so it
// walked every path through a recursive class, and it answered "not sendable"
// past 64 types on one path.
//
// Every row is red on the base. The first has no end there, and allocates as it
// goes, so a limit on memory ends it: a slow machine cannot reach that limit
// with a correct compiler, as it could a time limit.

#include <sys/resource.h>
#include <unistd.h>

#include <fstream>
#include <new>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/sema_support.hpp"
#include "test_harness.hpp"

using bezel::test::parseAndTypecheckGated;
using bezel::test::runAot;

namespace {

// Lets this process allocate `bytes` more for one scope. The tests run one at a
// time in a shard process, so no sibling observes it.
class ScopedAllocationLimit {
public:
    explicit ScopedAllocationLimit(rlim_t bytes) {
        rlim_t total = 0, resident = 0, shared = 0, text = 0, lib = 0, data = 0;
        std::ifstream statm("/proc/self/statm");  // proc(5): in pages
        statm >> total >> resident >> shared >> text >> lib >> data;
        ok_ = statm && ::getrlimit(RLIMIT_DATA, &saved_) == 0;
        if (!ok_) return;
        struct rlimit lowered = saved_;
        lowered.rlim_cur =
            data * static_cast<rlim_t>(::sysconf(_SC_PAGESIZE)) + bytes;
        ok_ = ::setrlimit(RLIMIT_DATA, &lowered) == 0;
    }
    ~ScopedAllocationLimit() {
        if (ok_) ::setrlimit(RLIMIT_DATA, &saved_);
    }
    bool ok() const { return ok_; }

private:
    struct rlimit saved_{};
    bool ok_ = false;
};

const std::string kSendable = R"bzl(module M;
import System;
public class S<T> where T: sendable
  public static method Ok(): int => 7;
end S;
)bzl";

std::string askAbout(const std::string& type) {
    return "public class Program\n"
           "  public static method Main(): int\n"
           "    Console.WriteLine(S<" + type + ">.Ok());\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

// The issue's own class: 24 instantiations, and paths without end.
const char* const kFourParameters = R"bzl(public sealed class P<A, B, C, D>
  public property V: A? := null;
  private owned _s0: P<B, A, C, D>? := null;
  private owned _s1: P<A, C, B, D>? := null;
  private owned _s2: P<A, B, D, C>? := null;
  private owned _r: P<B, C, D, A>? := null;
end P;
)bzl";

// 120 instantiations of one class.
const char* const kFiveParameters = R"bzl(public sealed class P<A, B, C, D, E>
  public property V: A? := null;
  private owned _s0: P<B, A, C, D, E>? := null;
  private owned _s1: P<A, C, B, D, E>? := null;
  private owned _s2: P<A, B, D, C, E>? := null;
  private owned _s3: P<A, B, C, E, D>? := null;
  private owned _r: P<B, C, D, E, A>? := null;
end P;
)bzl";

}  // namespace

BEZEL_TEST(sendable_decided_once_11091, four_permuted_parameters_spec_30_14) {
    const std::string source = kSendable + kFourParameters +
                               askAbout("P<int, string, long, bool>");
    bool admitted = false;
    {
        ScopedAllocationLimit limit(rlim_t{512} << 20);
        BEZEL_EXPECT_TRUE(limit.ok());
        try {
            admitted = !parseAndTypecheckGated(source).diagnostics.hasErrors();
        } catch (const std::bad_alloc&) {
        }
    }
    BEZEL_EXPECT_TRUE(admitted);
}

BEZEL_TEST(sendable_decided_once_11091, five_permuted_parameters_spec_30_14) {
    auto r = runAot(kSendable + kFiveParameters +
                    askAbout("P<int, string, long, bool, byte>"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}

// The value-type rule: "a record is sendable iff it is not borrow-bearing and
// every field's type is sendable", however deep the records are nested.
BEZEL_TEST(sendable_decided_once_11091, seventy_nested_records_spec_30_14) {
    std::string records = "public record R0(A: int);\n";
    for (int i = 1; i <= 70; ++i)
        records += "public record R" + std::to_string(i) + "(A: R" +
                   std::to_string(i - 1) + ");\n";
    auto r = runAot(kSendable + records + askAbout("R70"));
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}
