// fix #11067 (§14.6, v0.370): the bounded-instantiation-closure rule admits
// a substitution that is "a closed type (a type containing no type parameter)",
// and a BUILT-IN type is closed. The closed-type walk took every
// declaration-less Named type for a bare type PARAMETER, so `P<DateTime>`,
// `P<Guid>`, `P<Mutex>`, `P<StringBuilder>`, `P<Type>` and `P<Array<int>>`
// were refused as "a growing argument".
//
// The row is red on the base. The shape that must STAY refused — a growing
// closure such as `P<Array<T>>` — is a conformance-corpus case: it is green
// on the base and pins nothing about this fix.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

void prints(const bezel::test::JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const char* const kClosedArguments = R"bzl(module M;
import System.Collections.Generic;
import System.Threading;
public sealed class WithDateTime<T>
  public owned Next: WithDateTime<DateTime>? := null;
end WithDateTime;
public sealed class WithGuid<T>
  public owned Next: WithGuid<Guid>? := null;
end WithGuid;
public sealed class WithMutex<T>
  public owned Next: WithMutex<Mutex>? := null;
end WithMutex;
public sealed class WithType<T>
  public owned Next: WithType<Type>? := null;
end WithType;
public sealed class WithArray<T>
  public owned Next: WithArray<Array<int>>? := null;
end WithArray;
public class C
  public static method Main(): int
    using var a := new WithDateTime<int>();
    using var b := new WithGuid<int>();
    using var c := new WithMutex<int>();
    using var d := new WithType<int>();
    using var e := new WithArray<int>();
    Console.WriteLine("ok");
    return 0;
  end Main;
end C;
)bzl";

}  // namespace

BEZEL_TEST(growing_builtin_argument_11067,
           a_builtin_type_argument_is_a_closed_type_spec_14_6) {
    prints(runAot(kClosedArguments), "ok\n");
}
