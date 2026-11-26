// fix #8746 — the #8450 RESIDUAL: a collection literal at the stdlib §5
// `IEnumerable<T>` parameter was still ACCEPTED at two more RECEIVER
// spellings, and the query local degraded to a zero value (spec §15.4,
// v0.357; stdlib §5 / §9.6).
//
// WHAT #8450 FIXED. spec §15.4 (v0.357): "A collection literal has no
// standalone type. It is well-typed only in a context that provides the target
// type", and the CLOSED list of target types that admit collection literals
// names NO interface — "A collection literal in a position where no target type
// is determinable is a compile error". stdlib §5's `Concat` / `Zip` / `Union` /
// `Intersect` / `Except` declare `other` as an INTERFACE parameter
// (`Concat(other: IEnumerable<T>)`, `Zip<U, R>(other: IEnumerable<U>, combine:
// (T, U) -> R)`, `Union`/`Intersect`/`Except(other: IEnumerable<T>)`), so a
// collection literal at that position has no determinable target type.
//
// THE RESIDUAL (measured on the base of this branch, r30-c1 @ 09c810252):
// #8450's refusal covered ONE receiver spelling — the `.`-spelled one over a
// built-in collection — and TWO more spellings reached the same §5 block with
// the same ill-formed literal, still ACCEPTED (with only codegen's #2434
// "degraded to a zero-initialized value" warning):
//
//   (1) the `?.` spelling — `var a: Array<int>? := [1]; ... a?.Concat([2, 3])`.
//       §7.5 rule 2 (v0.359): "`x?.M` resolves `M` as `x.M` does" — the two
//       spellings of ONE member must reach ONE answer. The `?.` CALL is typed
//       by a SPECULATIVE `.` twin whose diagnostics are rolled back, which is
//       why #8450's refusal never reached this spelling;
//   (2) the `string` receiver — `"abc".Concat(["x"])`. stdlib §9.6 (v0.360)
//       declares `public class String: IEnumerable<char>, IComparable<string>,
//       IEquatable<string>` — "It implements `IEnumerable<char>`, so strings may
//       be iterated with `for`" — so §5's `extension IEnumerable<T>` block
//       REACHES a `string` receiver, with T = char, and the literal is just as
//       ill-formed there as on any other receiver.
//
// ORACLE. The oracle is the DIAGNOSTIC (a silent acceptance is invisible in an
// exit code): each reject row pins the §15.4 refusal text AND that the
// rejection happened at COMPILE TIME with a real location. The pin row keeps
// #8450's own `.`-spelled refusal; the control row keeps a CONFORMING `other`
// argument accepted at the `?.` spelling.
//
// The ARGUMENT's TYPE (not the literal) is the #9451 lane's file
// (tests/sema/stdlib_5_linq_other_arg_type_9451_test.cpp) — this file is
// about the collection LITERAL and the receiver spelling it is reached
// through.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// Assert the program is REJECTED at compile time with `needle` in the message.
void expectRejected(const std::string& prog, const std::string& needle) {
    JitResult r = runAot(prog);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle.c_str()));
}

// Assert the program COMPILES, runs to completion, and prints exactly `out`.
void expectStdout(const std::string& prog, const std::string& out) {
    JitResult r = runAot(prog);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The §15.4 refusal, naming the interface the parameter declares.
std::string interfaceRefusal(const std::string& iface) {
    return "cannot target the interface type `" + iface + "`";
}

std::string prog(const std::string& body) {
    return "module M8746; public class Program public static method Main(): int " +
           body + " return 0; end Main; end Program;";
}

}  // namespace

// ===========================================================================
// THE REJECTIONS — the two receiver spellings #8450's refusal did not reach.
// ===========================================================================

// ROW 1 — the `?.` spelling on a nullable receiver. §7.5 rule 2: "`x?.M`
// resolves `M` as `x.M` does", so the literal is as ill-formed here as on the
// `.` spelling.
BEZEL_TEST(spec_15_4_linq_ienumerable_literal_receiver_8746,
           nullcond_receiver_literal_is_rejected) {
    expectRejected(
        prog("var a: Array<int>? := [1]; "
             "var q := a?.Concat([2, 3]); "
             "Console.WriteLine(q!.Count()); "),
        interfaceRefusal("IEnumerable<int>"));
}

// ROW 2 — the `string` receiver. stdlib §9.6: `String: IEnumerable<char>`,
// so §5's block reaches it with T = char and the `other` parameter is
// `IEnumerable<char>`.
BEZEL_TEST(spec_15_4_linq_ienumerable_literal_receiver_8746,
           string_receiver_literal_is_rejected) {
    expectRejected(
        prog("var q := \"abc\".Concat([\"x\"]); "
             "Console.WriteLine(q.Count()); "),
        interfaceRefusal("IEnumerable<char>"));
}

// ===========================================================================
// THE PIN + THE CONTROL — #8450's own refusal stands, and a conforming
// `other` argument stays ACCEPTED at the `?.` spelling.
// ===========================================================================

// PIN — the `.`-spelled receiver over a built-in collection keeps #8450's
// refusal: the two spellings must answer alike (§7.5 rule 2).
BEZEL_TEST(spec_15_4_linq_ienumerable_literal_receiver_8746,
           dot_receiver_literal_is_still_rejected) {
    expectRejected(
        prog("var a: Array<int> := [1]; "
             "var q := a.Concat([2, 3]); "
             "Console.WriteLine(q.Count()); "),
        interfaceRefusal("IEnumerable<int>"));
}

// CONTROL — a CONFORMING `other` argument at the `?.` spelling is still
// accepted: the refusal is about the literal, not about the spelling.
BEZEL_TEST(spec_15_4_linq_ienumerable_literal_receiver_8746,
           nullcond_receiver_conforming_argument_is_accepted) {
    expectStdout(
        prog("var a: Array<int>? := [1]; "
             "var b := new Array<int>(); b.Add(2); "
             "var q := a?.Concat(b); "
             "Console.WriteLine(q!.Count()); "),
        "2\n");
}
