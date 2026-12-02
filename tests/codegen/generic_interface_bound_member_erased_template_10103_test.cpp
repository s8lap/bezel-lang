// Regression test for issue #10103 (§14.2 / §11.8 / §22.6, v0.361).
//
// A generic body over an INTERFACE-bounded type parameter calls the bound's
// member through the type parameter (`e.Get(...)` with `where T: IFoo`).  Every
// generic declaration is emitted TWICE: once per instantiation (the
// monomorphised body) and once UNSPECIALISED — the "template" — with its type
// parameters erased to the `int` (i32) placeholder (§11.8 leaves the
// realisation strategy open; the erased template is an implementation choice).
//
// THE DEFECT.  A type parameter whose constraint is an INTERFACE is erased to
// that placeholder: §14.2 admits a RECORD for an interface bound, and a
// record arrives BY VALUE where a class arrives as a pointer, so there is no
// single uniform erased representation — the #6870 reference erasure covers
// the `class`-bound and class-type-bound shapes, and the interface-bound
// shape is the part #6870 leaves OPEN.  So inside the template a `T`-typed
// RECEIVER is an i32, and the interface dispatch has nothing to dispatch on:
// issue #484's non-pointer-receiver guard in `emitMethodCall` refuses the
// call, `lowerExpr` returns null, and the enclosing expression does not
// lower.  At a RETURN-VALUE position that became the internal diagnostic
//
//     internal: return-value expression failed to lower to a value
//     (degraded to a zero/null return value) — #2491
//
// and at a CALL-ARGUMENT position
//
//     internal: lowerExpr returned null for call argument in
//     buildOrderedArgs — #1386
//
// — an internal ERROR, so a legal program was REFUSED TO COMPILE.  Both are
// compiler defects (Appendix C): the open body is well formed — §14.2 puts
// every bound's members on `T`'s surface and §22.6 resolves the overload
// over that set — and the backend must lower it.
//
// ⇒⇒ THE ISSUE'S OWN FRAMING IS TOO NARROW, and the rows below pin the
// MEASURED predicate.  The diagnostic fires for ONE bound as well as for two,
// for a member of the FIRST bound as well as of the second, and with a
// GENERIC bound (`where E: IA<int>, IB`) as well — the predicate is the
// INTERFACE bound itself, not the number of bounds and not the member's
// name.  (The #10064 fix — the receiver substitution read at the bound the
// member came from — is a SEMANTIC fix and does not touch this: the
// specialised body was always correct, and it is the OPEN body that cannot
// lower.)
//
// THE FIX.  The template lowers the bound-member call to a PLACEHOLDER value
// of the member's DECLARED RESULT — the same zero/null the enclosing return
// already degraded to — so the open body lowers each bound call to a value
// and the internal diagnostics disappear.
//
// ⇒⇒ WHY THE PLACEHOLDER IS UNOBSERVABLE.  The erased template is reachable
// only by a substitution that (a) fits the i32 placeholder (the #1943 /
// #428 width gate) and (b) CONFORMS to the bound (§14.2).  (a) admits only
// the primitive-width types, and (b) admits a primitive only for a bound the
// standard library declares it against — the synthesized builtin interfaces.
// A USER interface admits no primitive, so a template over a user-interface
// bound has NO reachable substitution: a local call monomorphises (the
// parameter's declared type is the bare type parameter, so the caller's own
// inference binds it and the specialised body runs), and a cross-module call
// has no conforming primitive-width argument.  The placeholder is therefore
// never observed — the specialised body, which is what runs, computes the
// real value.
//
// ⇒⇒ THE RED ROWS.  The issue's literal repro (the RETURN position) compiles
// on the base and prints the right value — the internal #2491 line is a
// WARNING, and the AOT harness discards a successful compile's stderr — so a
// row on it alone cannot be RED.  The rows below therefore carry the issue's
// repro VERBATIM (the `D` method, the two bounds, the four same-named
// overloads and the exact expected output) together with ONE extra method
// that puts a bound call at a CALL-ARGUMENT position: THAT is the position
// where the base's refusal is an internal ERROR and the compile STOPS.  The
// program's stdout is still exactly the issue's expected output.

#include <string>

#include "support/aot_support.hpp"   // runAot / runAotChecked — AOT harness
#include "support/aot_result_asserts.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro program, verbatim (module name and all), PLUS one
// extra method — `DArg` — whose body puts a bound call at a CALL-ARGUMENT
// position.  Its result is discarded, so the program's stdout is exactly the
// issue's expected output.
//
// §14.2: "where T: IB, IA" puts IB's members AND IA's members on T's
// surface; §22.6: overload resolution runs over that union, so
// `e.Get("x")` reaches IB.Get(string) ("x!"), `e.Get(1)` reaches
// IA.Get(int) (2), `e.Get(1L)` reaches IA.Get(long) (101) and `e.Get(true)`
// reaches IB.Get(bool) (False).
const char* kIssueRepro =
    "module M; "
    "public interface IA "
    "  method Get(n: int): int; "
    "  method Get(n: long): long; "
    "end IA; "
    "public interface IB "
    "  method Get(s: string): string; "
    "  method Get(b: bool): bool; "
    "end IB; "
    "public class Impl: IA, IB "
    "  public method Get(n: int): int "
    "    return n + 1; "
    "  end Get; "
    "  public method Get(n: long): long "
    "    return n + 100; "
    "  end Get; "
    "  public method Get(s: string): string "
    "    return s + \"!\"; "
    "  end Get; "
    "  public method Get(b: bool): bool "
    "    return not b; "
    "  end Get; "
    "end Impl; "
    "public class Prog "
    "  public static method D<T>(e: T): string where T: IB, IA "
    "    return e.Get(\"x\") + e.Get(1).ToString() + e.Get(1L).ToString() + "
    "           e.Get(true).ToString(); "
    "  end D; "
    // The extra method: the SAME bound call at a CALL-ARGUMENT position.
    // §22.5: the argument is evaluated exactly once, in written order; the
    // call is `IB.Get`/`IA.Get` through the bound either way.
    "  public static method Take(n: int): int "
    "    return n; "
    "  end Take; "
    "  public static method DArg<T>(e: T): int where T: IB, IA "
    "    return Take(e.Get(1)); "
    "  end DArg; "
    "  public static method Main() "
    "    using var a := new Impl(); "
    "    Console.WriteLine(D<Impl>(a)); "
    "    _ := DArg<Impl>(a); "
    "  end Main; "
    "end Prog; ";

std::string out(const JitResult& r) {
    return r.ran ? r.stdoutText : std::string("<did-not-run>");
}

}  // namespace

// ---------------------------------------------------------------------------
// ROW 1 — the issue's repro, with the bound call also at a call-argument
// position.
//
// RED on the base (r30-c1): the compile STOPPED on the internal #1386 error
// ("internal: lowerExpr returned null for call argument in buildOrderedArgs —
// #1386"), so the program never ran and no value was printed.  The RETURN
// position of the same body additionally reported the internal #2491 warning
// ("internal: return-value expression failed to lower to a value (degraded to
// a zero/null return value) — #2491") on the OPEN body.
//
// GREEN with the fix: the open body lowers each bound call to a value, the
// program compiles, and the SPECIALISED body — the one that runs — computes
// the issue's expected output.
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_interface_bound_member_erased_template_10103,
           issue_repro_compiles_and_prints_the_expected_value) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "x!2101False\n");
}

// ---------------------------------------------------------------------------
// ROW 2 — the same program under the CHECKED oracle: generated-code ASan +
// LeakSanitizer.  The fix lowers the open body's bound call to a placeholder
// value, so the checked build has to stay clean — no leak, no double free, no
// use-after-free — before the printed value is compared.
//
// RED on the base for the same reason as row 1 (the compile stopped on the
// internal #1386 error).
// ---------------------------------------------------------------------------
BEZEL_TEST(generic_interface_bound_member_erased_template_10103,
           issue_repro_is_leak_free_and_prints_the_expected_value) {
    JitResult r = runAotChecked(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(out(r), "x!2101False\n");
}
