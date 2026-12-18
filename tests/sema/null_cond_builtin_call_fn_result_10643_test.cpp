// Regression test for issue #10643 -- the `?.` CALL of a built-in / LINQ
// member whose RESULT is a FUNCTION type was left UNTYPED, so the read-out
// converted to ANY type and the CALL of it was DROPPED (the program answered
// the previous value, 0).
//
// THE DEFECT.
//
//   spec §7.5 (v0.362), *Null-conditional access*, verbatim:
//
//     "`x?.M` returns null if `x` is null; otherwise it performs the access.
//      The result type is always nullable"
//
//   spec §7.6 (v0.362), *Null-conditional call*, verbatim:
//
//     "A function value of nullable function type may be invoked with `?(...)`:
//      ... The result type is nullable (or `()` for procedure-typed values).
//      **Evaluation** is §7.5's: the function-valued operand is evaluated
//      first, and when it is null the invocation does not occur and the
//      argument expressions are not evaluated"
//
//   spec §27.2 (v0.362), *Nullable function types*, verbatim:
//
//     "var callback: ((int) -> bool)?;       // nullable function returning bool
//      ... The parentheses around the function type are required before `?`."
//
//   So a `?.` call whose member's result is a FUNCTION value has the SAME
//   result type the `.` spelling has, lifted to nullable: `Fn?`. The nullable
//   function type EXISTS (§27.2), so the result is a value, not a hole.
//
//   WHERE IT WAS LOST (measured, in sema).
//
//   The `?.` CALL of a built-in / LINQ member is typed by the SPECULATIVE `.`
//   TWIN that `typeCall` builds for it (fix #6529, v0.338): the twin is a
//   synthetic `.` call over a placeholder carrying the receiver's
//   (non-nullable) type, and the twin's result type was copied onto the `?.`
//   node -- under one guard:
//
//       if (clean && twinTy && twinTy->kind != TypeRef::Kind::Function)
//           ctx_.setExprType(&ce, twinTy);
//
//   A FUNCTION-typed twin result was DISCARDED. The `?.` node was therefore
//   left UNTYPED, and an UNTYPED `?.` node is a SILENT ACCEPT (no diagnostic
//   at all): `var z: string := a?.First();` over an `Array<Fn>?` compiled --
//   and then corrupted the heap, because the fnval pointer was stored in a
//   `string` slot (measured on the base: "double free or corruption (out)",
//   rc 134). The CALL of the untyped read-out was dropped as well (the #2491
//   / #2961 backstop), so `n := f!();` stored nothing and the program
//   answered the PREVIOUS value (0) where the element's value was expected.
//
//   THE CHAIN'S TWIN ALREADY DID THE RIGHT THING. fix #6070 (v0.357) lifts
//   the chain twin's result to nullable INCLUDING a function-typed one --
//   "§7.6: a nullable function type exists" -- because leaving it
//   non-nullable admitted a direct call of the null result (SIGSEGV). The
//   CALL twin had no such reason: §7.5 says the `?.` result is ALWAYS
//   nullable, and §27.2 says a nullable function type exists.
//
// THE ORACLE.
//
//   The VALUE rows assert the EXACT stdout of the AOT program (the strict
//   `runAot` path, not the deprecated in-process JIT harness): the element's
//   value over a non-null receiver, `null` over a null one.
//
//   The REJECTION row asserts the POSITIVE refusal that a TYPED read-out
//   earns: `var z: string := a?.First();` is not implicitly convertible
//   (§5.1) -- exactly the refusal the same shape over a USER method
//   (`Box?` + `c?.Get()` where `Get(): Fn`) already earned.
//
//   The CONTROL row asserts that the NON-function `?.` call is untouched (it
//   is green on BOTH arms, so a "refuse everything" or "lower nothing"
//   regression cannot pass), and the leak row is the boundary control a
//   corpus case cannot express (§28.9: the `?.` read-out of a runtime-managed
//   value takes a reference of its OWN, and the scope must release it).
//
//   No row asserts the ABSENCE of a diagnostic on a program that ran, so no
//   row is vacuous in the `check_vacuous_tests` sense (#3138).
//
// Cite: spec §7.5, §7.6, §27.1, §27.2 (v0.362), §5.1 (v0.362), §7.4 (v0.362),
// §9.7 / §28.9 (v0.362); stdlib §4.4, §5 (v0.362).

#include <string>

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains
#include "support/aot_support.hpp"  // runAot / runAotOut / runAotChecked
#include "support/sema_support.hpp"
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotOut;

namespace {

// The CHECKED (generated-code ASan / LSan) oracle for the rows that allocate
// on the `?.` paths: no diagnostic, the program RUNS, exits 0 -- a leak or a
// double free is a non-zero exit -- and prints exactly `out`. A toolchain
// skip is LOUD, never absorbed.
void expectRunsChecked(const std::string& source, const char* out) {
    auto r = runAotChecked(source);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(out));
}

}  // namespace

// ---------------------------------------------------------------------------
// THE VALUE ROWS -- the `?.` CALL of a built-in / LINQ member whose result is
// a FUNCTION value is a VALUE, and the value is the element's.
// ---------------------------------------------------------------------------

// The issue's own repro, VERBATIM: `a?.First()` over an `Array<Fn>?`.
// Before the fix the CALL of the read-out was dropped (the #2491 / #2961
// backstop fired) and the program answered 0 where the element's value was
// expected.
BEZEL_TEST(null_cond_builtin_call_fn_result_10643,
           array_fn_element_first_call_answers_the_element_7_5) {
    BEZEL_EXPECT_EQ(runAotOut(R"bzl(
module M;
import System;
type Fn := () -> int;
public class Program
  static method Use(a: Array<Fn>?): int
    var f := a?.First();
    var n := 0;
    if f <> null then n := f!(); end if;
    return n;
  end Use;
  public static method Main(): int
    var a := new Array<Fn>();
    a.Add(lambda() => 42);
    Console.WriteLine(Program.Use(a));
    return 0;
  end Main;
end Program;
)bzl"),
        "42");
}

// The same read-out over a NULL receiver is null (§7.5), and the non-null one
// is USABLE: compared to null, and called. Before the fix the CALL of the
// untyped read-out was dropped, so the non-null path answered 0.
BEZEL_TEST(null_cond_builtin_call_fn_result_10643,
           null_receiver_yields_a_null_function_result_7_5) {
    BEZEL_EXPECT_EQ(runAotOut(R"bzl(
module M;
import System;
type Fn := () -> int;
public class Program
  static method Use(a: Array<Fn>?): int
    var f := a?.First();
    if f = null then return -1; end if;
    return f!();
  end Use;
  public static method Main(): int
    var a := new Array<Fn>();
    a.Add(lambda() => 42);
    Console.WriteLine(Program.Use(a));
    Console.WriteLine(Program.Use(null));
    return 0;
  end Main;
end Program;
)bzl"),
        "42\n-1");
}

// The result is PASSED to another method as the `Fn?` §7.6's nullable
// function type is: the callee invokes it with `?(...)` -- the no-op call
// over a null function value -- and the caller invokes it with `!` after the
// narrowing. Before the fix the second call was dropped (the untyped
// read-out had no callee kind), so the whole expression degraded to 0.
BEZEL_TEST(null_cond_builtin_call_fn_result_10643,
           fn_result_is_passed_as_a_nullable_function_value_7_6) {
    BEZEL_EXPECT_EQ(runAotOut(R"bzl(
module M;
import System;
type Fn := () -> int;
public class Program
  static method Call(f: Fn?): int
    return f?() ?? -1;
  end Call;
  static method Use(a: Array<Fn>?): int
    var f := a?.First();
    if f = null then return -1; end if;
    return Program.Call(f) + f!();
  end Use;
  public static method Main(): int
    var a := new Array<Fn>();
    a.Add(lambda() => 42);
    Console.WriteLine(Program.Use(a));
    Console.WriteLine(Program.Use(null));
    return 0;
  end Main;
end Program;
)bzl"),
        "84\n-1");
}

// The whole MEMBER family whose result is the element: the throwing accessors
// (`First` / `Last` / `Single` / `ElementAt`) and the `*OrNull` tier
// (stdlib §5's `FirstOrNull`, which forms the `T?` at the element type).
BEZEL_TEST(null_cond_builtin_call_fn_result_10643,
           fn_element_member_family_answers_each_element_7_5) {
    BEZEL_EXPECT_EQ(runAotOut(R"bzl(
module M;
import System;
type Fn := () -> int;
public class Program
  static method Use(a: Array<Fn>?): int
    var l := a?.Last();
    var s := a?.Single();
    var e := a?.ElementAt(0);
    var fo := a?.FirstOrNull();
    var n := 0;
    if l <> null then n := n + l!(); end if;
    if s <> null then n := n + s!(); end if;
    if e <> null then n := n + e!(); end if;
    if fo <> null then n := n + fo!(); end if;
    return n;
  end Use;
  public static method Main(): int
    var a := new Array<Fn>();
    a.Add(lambda() => 42);
    Console.WriteLine(Program.Use(a));
    Console.WriteLine(Program.Use(null));
    return 0;
  end Main;
end Program;
)bzl"),
        "168\n0");
}

// The `*OrNull` tier over the BORROWING LIST INTERFACE head (stdlib §5's
// `IEnumerable<T>.FirstOrNull(): T?`), which is the head #10258 typed for the
// `.` spelling. The `?.` spelling over the same head was left UNTYPED for the
// same reason -- a FUNCTION-typed twin result was discarded -- so the call
// degraded to a zero/null return.
BEZEL_TEST(null_cond_builtin_call_fn_result_10643,
           or_null_tier_over_a_list_interface_answers_the_element_7_5) {
    BEZEL_EXPECT_EQ(runAotOut(R"bzl(
module M;
import System;
type Fn := () -> int;
public class Program
  static method Use(a: IList<Fn>?): int
    var f := a?.FirstOrNull();
    if f = null then return -1; end if;
    return f!();
  end Use;
  public static method Main(): int
    var a := new Array<Fn>();
    a.Add(lambda() => 42);
    Console.WriteLine(Program.Use(a));
    Console.WriteLine(Program.Use(null));
    return 0;
  end Main;
end Program;
)bzl"),
        "42\n-1");
}

// ---------------------------------------------------------------------------
// THE REJECTION ROW -- a TYPED read-out is not convertible to ANY type.
// ---------------------------------------------------------------------------

// §5.1: the read-out's type is `Fn?`, and `string` is not implicitly
// convertible from it. Before the fix the read-out carried NO type at all, so
// this program was a SILENT ACCEPT -- the same class of silent accept that
// fix #9941 / #7423 describe for their own receivers -- and it corrupted the
// heap (measured on the base: "double free or corruption (out)", rc 134),
// because the fnval pointer was stored in a `string` slot. The USER-method
// twin of this shape (`Box?` + `c?.Get()` where `Get(): Fn`) was already
// REFUSED with this very diagnostic; the built-in / LINQ `?.` call now
// refuses it too.
BEZEL_TEST(null_cond_builtin_call_fn_result_10643,
           fn_result_is_not_implicitly_convertible_to_a_string_5_1) {
    auto r = runAot(R"bzl(
module M;
import System;
type Fn := () -> int;
public class Program
  static method Use(a: Array<Fn>?): int
    var z: string := a?.First();
    return z.Length;
  end Use;
  public static method Main(): int
    var a := new Array<Fn>();
    a.Add(lambda() => 42);
    Console.WriteLine(Program.Use(a));
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `z` has a type that is not implicitly "
           "convertible to the target type"));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// THE CONTROL ROWS.
// ---------------------------------------------------------------------------

// The NON-function `?.` call is unchanged (§7.5: the result is always
// nullable, whatever the member's result type). BASE-GREEN BOUNDARY CONTROL:
// green on the base arm and on the fixed arm alike -- it catches a wrong fix
// that dropped the §7.5 nullable lift, or that refused every `?.` call on a
// built-in head.
BEZEL_TEST(null_cond_builtin_call_fn_result_10643,
           non_function_null_conditional_call_is_unchanged_7_5) {
    BEZEL_EXPECT_EQ(runAotOut(R"bzl(
module M;
import System;
public class Program
  static method Use(a: Array<int>?): int
    var f := a?.First();
    if f = null then return -1; end if;
    return f!;
  end Use;
  public static method Main(): int
    var a := new Array<int>();
    a.Add(42);
    Console.WriteLine(Program.Use(a));
    Console.WriteLine(Program.Use(null));
    return 0;
  end Main;
end Program;
)bzl"),
        "42\n-1");
}

// §28.9 / §9.7: a read-out copy of a runtime-managed value takes a reference
// of its OWN -- so the `?.` read-out of a function value is an OWNED ALIAS,
// and the scope that holds it must release it exactly once. 200 iterations
// over a FRESH array (a fresh closure each time, so an unbalanced retain
// would be an unreachable block, not a still-reachable one) under the checked
// ASan/LSan oracle: a leak or a double free is a non-zero exit. A corpus
// case cannot express a leak oracle, so this row is a boundary control --
// red under a wrong fix that gives the `?.` read-out an owned alias the scope
// never releases.
BEZEL_TEST(null_cond_builtin_call_fn_result_10643,
           fn_result_read_out_releases_its_own_alias_200_times_28_9) {
    expectRunsChecked(R"bzl(
module M;
import System;
type Fn := () -> int;
public class Program
  public static method Main(): int
    var i := 0;
    var sum := 0;
    while i < 200 do
      var b := new Array<Fn>();
      b.Add(lambda() => 42);
      var f := b?.First();
      if f <> null then sum := sum + f!(); end if;
      i := i + 1;
    end while;
    Console.WriteLine(sum);
    return 0;
  end Main;
end Program;
)bzl",
        "8400\n");
}
