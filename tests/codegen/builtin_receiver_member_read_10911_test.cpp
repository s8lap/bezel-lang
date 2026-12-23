// Codegen — a unit method of a built-in type on a receiver that is not a plain
// local, in a body compiled for a type argument (#10911).
//
// §14.1: "an instantiation is the constructed type or constructed member
// obtained by substituting type arguments for its type parameters". Stdlib
// §6.1 declares `ThrowIfCancellationRequested` on `CancellationToken`, and a
// body's own type parameter has no part in that. The call was lowered, and then
// refused as a member that codegen cannot dispatch, because the instructions of
// the receiver could not be told apart from those of the call.
//
// The counter shows that the receiver and the call each run once.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

std::string run(const std::string& body) {
    auto r = runAot(R"BZ(
module M;
import System;
import System.Threading;
class Holder
  public owned readonly Cts: CancellationTokenSource := new CancellationTokenSource();
  public Count: int := 0;
  public method Self(): Holder
    this.Count := this.Count + 10;
    return this;
  end Self;
  public method Get(): CancellationToken
    this.Count := this.Count + 1;
    return this.Cts.Token;
  end Get;
end Holder;
class C
  static method G<T>(x: T, h: Holder): T
)BZ" + body + R"BZ(
    return x;
  end G;
  public static method Main(): int
    using var h := new Holder();
    Console.WriteLine(G<int>(5, h));
    Console.WriteLine(G<string>("s", h));
    Console.WriteLine(h.Count);
    h.Cts.Cancel();
    try
      G<int>(6, h);
      Console.WriteLine("no throw");
    catch e: OperationCanceledException => Console.WriteLine("threw");
    end;
    Console.WriteLine(h.Count);
    return 0;
  end Main;
end C;
)BZ");
    return r.ran ? r.stdoutText : "<did-not-run>";
}

}  // namespace

BEZEL_TEST(codegen_builtin_receiver_member_read_10911,
           field_read_receiver_stdlib_6_1) {
    BEZEL_EXPECT_EQ(run("    h.Cts.Token.ThrowIfCancellationRequested();"),
                    "5\ns\n0\nthrew\n0\n");
}

BEZEL_TEST(codegen_builtin_receiver_member_read_10911,
           call_receiver_runs_once_stdlib_6_1) {
    BEZEL_EXPECT_EQ(run("    h.Get().ThrowIfCancellationRequested();"),
                    "5\ns\n2\nthrew\n3\n");
}

// A receiver that itself contains a call has a boundary of its own.
BEZEL_TEST(codegen_builtin_receiver_member_read_10911,
           nested_call_receivers_run_once_stdlib_6_1) {
    BEZEL_EXPECT_EQ(run("    h.Self().Get().ThrowIfCancellationRequested();"),
                    "5\ns\n22\nthrew\n33\n");
}

BEZEL_TEST(codegen_builtin_receiver_member_read_10911,
           two_calls_in_one_body_stdlib_6_1) {
    BEZEL_EXPECT_EQ(run("    h.Get().ThrowIfCancellationRequested();\n"
                        "    (h.Cts.Token).ThrowIfCancellationRequested();\n"
                        "    h.Get().ThrowIfCancellationRequested();"),
                    "5\ns\n4\nthrew\n5\n");
}
