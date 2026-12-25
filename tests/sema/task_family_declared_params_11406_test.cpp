// fix #11406 (stdlib §6.7 / §30.10 / §5.1, v0.377) — the `Task` family's
// STATIC helpers declared their parameter types in the standard library, and
// NOTHING checked an argument against them: `Task.WhenAll(5)` reached the code
// generator, which emitted the call with an `i32` where the runtime function
// wants a pointer, and the compiler ABORTED inside the LLVM verifier.
//
// THE RULE. stdlib §6.7 declares the `Task` statics and their parameter
// types:
//
//   public static method WhenAll(tasks: Array<Task>): Task;
//   public static method WhenAll<T>(tasks: Array<Task<T>>): Task<Array<T>>;
//   public static method WhenAll(owned tasks: OwningArray<Task>): Task;
//   public static method WhenAll<T>(owned tasks: OwningArray<Task<T>>):
//     Task<Array<T>>;
//   public static method WhenAll<T>(owned tasks: OwningArray<OwningTask<T>>):
//     OwningTask<OwningArray<T>> where T: class;
//   public static method WhenAny(tasks: Array<Task>): Task<int>;
//   public static method WhenEach(tasks: Array<Task>): IAsyncEnumerable<Task>;
//   public static method WhenEach<T>(tasks: Array<Task<T>>):
//     IAsyncEnumerable<Task<T>>;
//   public static method FromException(owned exception: Exception): Task;
//   public static method FromException<T>(owned exception: Exception): Task<T>;
//   public static method FireAndForget(owned task: Task);
//
// §30.10 states the same set for the specification. §5.1 decides whether an
// argument reaches a declared parameter type: an `int` is not an `Array<Task>`,
// an `Array<int>` is not an `Array<Task>`, an `int` is not an `Exception`, and
// an `int` is not a `Task`.
//
// THE DEFECT, MEASURED on this lane's base (`73022ecbf`, spec v0.377),
// `build/bezelc` rebuilt at that tip, one compile per row:
//
//   var i: int := 5;  var t := Task.WhenAll(i);
//     -> the COMPILER ABORTED: "Call parameter type does not match function
//        signature! … bezelc: codegen error: IR verification failed
//        (malformed IR emitted)".
//   var i: int := 5;  var t := Task.WhenAny(i);    -> the same abort.
//   var i: int := 5;  var t := Task.WhenEach(i);    -> the same abort.
//   var t := Task.FromException(5);                  -> the same abort.
//   var i: int := 5;  Task.FireAndForget(i);        -> the same abort.
//
// A COMPILER ABORT is the worst outcome a type mismatch can have: the
// program is neither accepted nor refused, the diagnostic names no rule, and
// the tool dies.
//
// THE FIX extends the ONE built-in parameter table (`kBuiltinParams` in
// `src/common/BuiltinRegistry.cpp`, the table #7200 introduced) with the
// `Task` family's declared parameter types, and extends the shared §5.1
// admission test (`ExprTC::builtinArgAdmitsKind`) with the three shapes those
// positions declare — an `Exception`-derived class, a `Task`-family VALUE, and
// an ARRAY of Task-family values.
//
// TEST MATRIX:
//
//   T1  the issue's EXACT repro and its five siblings — every one of the
//       `Task` family's statics, with an argument of the wrong type — are
//       REJECTED with the §5.1 refusal, and NOT with a compiler abort, an
//       IR-verification failure, a crash, or a signal.
//
//   T2  an `Array<int>` at `Task.WhenAll` is rejected too: the ELEMENT type
//       decides, not the collection's head.
//
//   T3  BOUNDARY CONTROLS (at most two):
//
//       (a) the GENERIC form — `Task.WhenAll<T>` over an `Array<Task<T>>` —
//           is still admitted and runs. A gate that read only the FIRST
//           declared form of the member (the non-generic `Array<Task>` one)
//           would refuse it; §22.6's overload selection admits an argument
//           when SOME candidate takes it.
//
//       (b) a USER class named `Task` is untouched: its own member is called
//           with its own declared parameter type. §2.3: only §3.4's reserved
//           row cannot be shadowed, and §2.7 rule 1 puts the current
//           module's declarations ahead of the always-available names — so
//           the built-in `Task` is not in the program at all.

#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"         // runAot / runAotChecked / runAotOut
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;
using bezel::test::runAotOut;

namespace {

constexpr std::string_view kSec51 = "\xC2\xA7" "5.1";

// A driver-level rejection row: the whole `bezelc` pipeline must refuse the
// program, name the `Task` member and §5.1's refusal, and must NOT abort,
// crash, or fail IR verification.
void expectTaskArgRejected(const std::string& body, const char* member) {
    std::string src = std::string("module M;\n\npublic class Program\n"
                                   "  public static method Main()\n") +
                      body +
                      "\n  end Main;\nend Program;\n";
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, (std::string("`Task.") + member + "`").c_str()));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "never implicitly convertible"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, std::string(kSec51).c_str()));
    // NOT a compiler abort, NOT an IR-verification failure, NOT a crash.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "IR verification failed"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "terminated by signal"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "Assertion"));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "malformed IR"));
}

}  // namespace

// ===========================================================================
// T1 — the issue's exact repro and its five siblings.
// ===========================================================================
BEZEL_TEST(sema_task_family_declared_params_11406,
           t1_whenall_with_an_int_rejected_stdlib_6_7) {
    // Pre-fix: the COMPILER ABORTED (malformed IR).
    expectTaskArgRejected("    var i: int := 5;\n    var t := Task.WhenAll(i);\n"
                           "    _ := t;",
                           "WhenAll");
}

BEZEL_TEST(sema_task_family_declared_params_11406,
           t1_whenany_with_an_int_rejected_stdlib_6_7) {
    expectTaskArgRejected("    var i: int := 5;\n    var t := Task.WhenAny(i);\n"
                           "    _ := t;",
                           "WhenAny");
}

BEZEL_TEST(sema_task_family_declared_params_11406,
           t1_wheneach_with_an_int_rejected_stdlib_6_7) {
    expectTaskArgRejected("    var i: int := 5;\n    var t := Task.WhenEach(i);\n"
                           "    _ := t;",
                           "WhenEach");
}

BEZEL_TEST(sema_task_family_declared_params_11406,
           t1_fromexception_with_an_int_rejected_stdlib_6_7) {
    expectTaskArgRejected("    var t := Task.FromException(5);\n    _ := t;",
                           "FromException");
}

BEZEL_TEST(sema_task_family_declared_params_11406,
           t1_fireandforget_with_an_int_rejected_stdlib_6_7) {
    expectTaskArgRejected("    var i: int := 5;\n    Task.FireAndForget(i);",
                           "FireAndForget");
}

// ===========================================================================
// T2 — the ELEMENT type decides: an `Array<int>` is not an `Array<Task>`.
// ===========================================================================
BEZEL_TEST(sema_task_family_declared_params_11406,
           t2_whenall_over_an_array_of_int_rejected_stdlib_6_7) {
    expectTaskArgRejected("    var arr: Array<int> := [1, 2];\n"
                           "    var t := Task.WhenAll(arr);\n    _ := t;",
                           "WhenAll");
}

// ===========================================================================
// T3 — BOUNDARY CONTROLS (two).
//
// The oracle: the plain `runAot`, NOT `runAotChecked`. The `Task` machinery
// is not LSan-clean in this compiler today — the repo's own
// `tests/codegen/task_combinators_test.cpp` says so at its §6.7 rows ("not
// LSan-clean by design since the borrowing Array<Task> cannot free its
// elements"), and a `Task.WhenAll` aggregate leaks the same way whatever the
// argument's type is. The fix under test here is a TYPE GATE, not a disposal
// change, so these two rows use the oracle the sibling rows use.
// ===========================================================================
BEZEL_TEST(sema_task_family_declared_params_11406,
           t3_control_generic_whenall_over_array_of_task_still_works_stdlib_6_7) {
    // §22.6: the call is applicable when SOME declared form takes the
    // argument. A gate that read only the FIRST form (the non-generic
    // `Array<Task>` one) would refuse this legal argument.
    BEZEL_EXPECT_EQ(
        runAotOut(
            "module M;\n"
            "public class Program\n"
            "  public static method Main()\n"
            "    var tt := Task.FromResult(1);\n"
            "    var arr: Array<Task<int>> := [tt];\n"
            "    using var w := Task.WhenAll(arr);\n"
            "    Console.WriteLine(\"ok\");\n"
            "  end Main;\n"
            "end Program;\n"),
        std::string("ok"));
}

BEZEL_TEST(sema_task_family_declared_params_11406,
           t3_control_user_class_named_task_is_untouched_stdlib_2_3) {
    // §2.3 / §2.7 rule 1: the USER's own `Task` wins over the always-available
    // name, so its own member is called with its own declared parameter type.
    // A gate that matched the built-in table by SPELLING would refuse the
    // `long` argument here.
    BEZEL_EXPECT_EQ(
        runAotOut(
            "module M;\n"
            "public class Task\n"
            "  public static method Delay(ms: long): int\n"
            "    return 1;\n"
            "  end Delay;\n"
            "end Task;\n"
            "public class Program\n"
            "  public static method Main()\n"
            "    var v: long := 200L;\n"
            "    Console.WriteLine(Task.Delay(v));\n"
            "  end Main;\n"
            "end Program;\n"),
        std::string("1"));
}
