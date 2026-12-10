// Regression tests for issue #10499 — a §7.4-NARROWED argument and a NULLABLE
// binding of the same type parameter through `Array<T>` (or `() -> T`) are
// ADMITTED, and the program then faults.
//
// THE ISSUE'S REPRO (v0.361, §14.5 *Agreement* / §14.2 / §22.6):
//
//     public static method G<T>(v: T, xs: Array<T>): int where T: IFoo
//     H.G(d, xs);            // d: Dog? narrowed non-null; xs: Array<Dog?>
//
// `T` is bound TWICE: to `Dog` at the bare-`T` position and to `Dog?` at the
// `Array<T>` position.
//
// THE RULES.
//
// §14.5 (v0.361), *Agreement*: "All bindings a type parameter receives — across
// arguments, lambda returns, and the target — must be the **same type**. Two
// different bindings are an inference failure: a compile error naming the type
// parameter and both types, remedied with explicit type arguments or an
// explicit cast."
//
// §22.6 (v0.361), *The argument's static type*: "The argument's static type is
// its type at the call: a read of a binding §7.4 has narrowed non-null is of
// its non-nullable type." So the narrowed `d` binds `Dog`, while the
// `Array<Dog?>` argument binds `Dog?` — TWO different bindings.
//
// §14.2 (v0.361): "a class or interface bound admits only non-nullable
// substitutions" — the `Dog?` binding satisfies no type bound, so the call is
// refused on that ground too.
//
// MEASURED on r30-c1 (db69d8c9d, `bezelc --sanitize=address`): the program was
// ADMITTED and the run SEGV'd —
//
//     ERROR: AddressSanitizer: SEGV on unknown address 0x000000000000
//     SUMMARY: AddressSanitizer: SEGV bezel in H$G$spec$Dog
//
// — because `xs[0]` is the `null` the literal put there, and the callee
// (specialised at the non-nullable `Dog`) calls `.Foo()` on it.
//
// THE SITE. The §14.5 phase-1 unification (`ExprTC::unifyArgSubst`) binds a
// bare type parameter to the ARGUMENT's type. It bound the argument's
// DECLARED type — and sema keeps a §7.4-narrowed read's type at the declared
// nullable one (§7.4 is a FLOW fact and does not rewrite the carrier's
// published type), so the narrowed `d` bound `Dog?` and the `Array<Dog?>`
// argument bound `Dog?` as well: the two bindings AGREED, and the §14.5
// agreement check had nothing to report.
//
// THE FIX. The inference now binds the argument's STATIC TYPE AT THE CALL
// (§22.6) — a §7.4-narrowed read is of its non-nullable type — so the
// narrowed `d` binds `Dog` and the `Array<Dog?>` argument binds `Dog?`. The
// two bindings disagree, which is an inference failure, and the call is
// refused with the house §14.1 / #896 diagnostic.
//
// The narrowed read is PUBLISHED (`SemaContext::markNarrowedValueRead`) at the
// same inference site, so codegen reaches the same verdict: it re-derives this
// binding for the monomorphized callee (`applyMethodGenericSubst`), and a
// callee monomorphized at a NULLABLE `T` would take the `{i8, T}` carrier
// while sema's substituted signature says the parameter is the bare `T` — the
// caller would read the callee's carrier as the bare value.
//
// ORACLE. `runAot`. The reject rows assert the rejection AND the diagnostic's
// own wording, so a row cannot pass on an unrelated rejection, and they assert
// the reject was a COMPILE-time reject with a real location (never a crash, a
// timeout or a sanitizer report).
//
// The ACCEPT row is the suite's NAMED BOUNDARY CONTROL: the brief's
// must-stay-admitted shape (`xs: Array<Dog>` with the narrowed `d`), over a
// 200-iteration loop so the ASan/LSan leg has a leak signal. It is RED on the
// BASE — the base binds the DECLARED `Dog?` at the bare-`T` position, which
// disagrees with the `Array<Dog>` binding, so the base REFUSES that legal
// call — and green with the fix. It is also RED under the wrong fixes the
// commit body names (a fix that refuses every narrowed read at a bound, or one
// that binds the declared type at both positions and so misses the
// disagreement). The admitting twin that is green on BOTH arms (an unbounded
// `G<T>` with an un-narrowed `d: Dog?` and an `Array<Dog?>`, where both
// bindings are `Dog?`) is a corpus candidate under the lane's probe directory
// (`corpus-candidates/`), not a gtest row.
//
// Cite: spec §14.5 (*Agreement*), §14.2 (a type bound admits only non-nullable
// substitutions), §22.6 (*The argument's static type*), §7.4 (the narrowing),
// v0.361. Related: #10449 / #8703 / #10107 (the §14.2 bound arm of the same
// inference), #896 (the diagnostic's own citation).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The house §14.1 / #896 disagreement diagnostic, in the compiler's own
// wording — the text the inference has drawn since #896.
constexpr const char* kInconsistentInference =
    "inconsistent type-argument inference: type parameter `T` cannot be bound "
    "to both `Dog` and a different type — all arguments for a type parameter "
    "must agree (\xC2\xA7" "14.1, #896)";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the EXACT expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
// LSan prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ═════════ The issue's repro ══════════════════════════════════════════════
//
// `H.G(d, xs)` with `d: Dog?` narrowed non-null and `xs: Array<Dog?>`.
//
// MEASURED on the pre-fix compiler (r30-c1, db69d8c9d, under ASan): the
// program COMPILED and the run SEGV'd — "SEGV on unknown address
// 0x000000000000 … in H$G$spec$Dog" — the null `xs[0]` receiving `.Foo()`.
//
// After the fix the program is REFUSED at compile time, so it never runs: no
// stdout, no exit code, and no null is ever dereferenced.
BEZEL_TEST(generic_narrowed_and_nullable_binding_agreement_10499,
           issue_repro_narrowed_dog_with_a_nullable_array_binding_rejected_spec_14_5) {
    auto r = runAot(R"BZ(
module Repro;
public interface IFoo
  method Foo(): int;
end IFoo;
public class Dog: IFoo
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
  public method Foo(): int return 7; end Foo;
end Dog;
public class H
  public static method G<T>(v: T, xs: Array<T>): int where T: IFoo
    return xs[0].Foo();
  end G;
end H;
public class Program
  public static method Run(d: Dog?)
    if d <> null then
      var xs: Array<Dog?> := [null];
      Console.WriteLine(H.G(d, xs));
    end if;
  end Run;
  public static method Main(): int
    Run(new Dog("d"));
    Run(null);
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kInconsistentInference));
    // No sanitizer report: the program never ran, so nothing was executed.
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// ═════════ The issue's second shape: the binding through `() -> T` ════════
//
// The same disagreement reached through the lambda RETURN slot instead of
// through `Array<T>`: the lambda's inferred return type binds `T` (§14.5
// phase 2), and it binds the NULLABLE `Dog?`.
//
// MEASURED on the pre-fix compiler: ADMITTED, and the run SEGV'd the same
// way ("SEGV … in H$G$spec$Dog").
BEZEL_TEST(generic_narrowed_and_nullable_binding_agreement_10499,
           issue_repro_narrowed_dog_with_a_nullable_lambda_binding_rejected_spec_14_5) {
    auto r = runAot(R"BZ(
module Repro;
public interface IFoo
  method Foo(): int;
end IFoo;
public class Dog: IFoo
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
  public method Foo(): int return 7; end Foo;
end Dog;
public class H
  public static method G<T>(v: T, f: () -> T): int where T: IFoo
    return f().Foo();
  end G;
end H;
public class Program
  public static method Run(d: Dog?)
    if d <> null then
      var e: Dog? := null;
      Console.WriteLine(H.G(d, lambda() => e));
    end if;
  end Run;
  public static method Main(): int
    Run(new Dog("d"));
    Run(null);
    return 0;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, kInconsistentInference));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// ═════════ Named boundary control (the brief's must-stay-admitted shape) ══
//
// The admitting twin of the issue's repro: the second argument binds the
// NON-nullable `Dog`, so the two bindings AGREE (`Dog` and `Dog`) and the
// `where T: IFoo` bound is satisfied by a non-nullable type argument (§14.2).
//
// MEASURED on the fix: this program is ADMITTED (rc=0) and prints the callee's
// value. The 200 iterations give the sanitizer leg a leak signal; the program
// leaks nothing.
//
// MEASURED on the BASE: the program is REFUSED — the base binds the DECLARED
// `Dog?` at the bare-`T` position, which DISAGREES with the `Array<Dog>`
// binding, so the base's §14.5 check rejects a legal call. The row is RED on
// the base for that reason (and green with the fix).
//
// WRONG FIX CAUGHT: a fix that refuses every narrowed read at a bound (one
// that reads the substitution's carried nullability instead of the §7.4
// facts), or one that binds the declared type at both positions and so misses
// the disagreement, refuses or breaks this row.
BEZEL_TEST(generic_narrowed_and_nullable_binding_agreement_10499,
           non_nullable_array_binding_with_a_narrowed_argument_stays_admitted_spec_14_5) {
    auto r = runAot(R"BZ(
module Repro;
public interface IFoo
  method Foo(): int;
end IFoo;
public class Dog: IFoo
  public Name: string;
  public constructor(n: string) Name := n; end constructor;
  public method Foo(): int return 7; end Foo;
end Dog;
public class H
  public static method G<T>(v: T, xs: Array<T>): int where T: IFoo
    return xs[0].Foo();
  end G;
end H;
public class Program
  public static method Run(d: Dog?): int
    var last: int := 0;
    for var i in 0..<200 do
      if d <> null then
        var xs: Array<Dog> := [new Dog("x")];
        last := H.G(d, xs);
      end if;
    end for;
    return last;
  end Run;
  public static method Main(): int
    Console.WriteLine(Run(new Dog("d")));
    return 0;
  end Main;
end Program;
)BZ");
    didNotCrash(r, 0, "7\n");
    assertNoLeak(r);
}
