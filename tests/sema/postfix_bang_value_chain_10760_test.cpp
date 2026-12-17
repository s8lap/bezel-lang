// Spec-derived tests for issue #10760 — spec §17.8 (postfix `!` is "purely
// a type-system assertion"), §22.3 (`ref`/`out` argument locations), §7.4
// (*Storage inside a narrowed nullable value*) and §17.6 (the assignable-
// location categories) (v0.361).
//
// THE DEFECT. Over a local or parameter of NULLABLE VALUE type `c: B1?`
// (B1 a record or other value type), the postfix `!` reads the VALUE of `c`
// — §17.8: "`x!` … is purely a type-system assertion (with a runtime null
// check); it does not move, copy, or borrow beyond what reading `x` already
// does" — so `c!.F` is a COMPONENT OF A TEMPORARY, not a storage location:
//
//   * `Mut(ref c!.F)` and `Mut(out c!.F)` are compile errors (§22.3's
//     assignable-storage-location categories do not include a component of a
//     temporary), and
//   * a plain store `c!.F := v` is a compile error too (§17.6's categories).
//
// MEASURED on the base r30-c1 (`6eb9781cc`): `Mut(ref c!.F)` compiled, ran,
// and printed the STALE value `2` — the callee's write landed in the
// temporary the postfix `!` produced, and the write was silently lost. The
// same held for `c!.F := v` and for `c!.Arr[0] := v`.
//
// The diagnostic for the `ref`/`out` shape names §7.4's copy-out spelling
// (`var p: B1 := c!; Mut(ref p.F); c := p;`), and the diagnostic for the
// store shape names the narrow-first spelling (§7.4's *Storage inside a
// narrowed nullable value*: `if c <> null then c.F := v; end;`).
//
// The ADMITTING shapes — a class-typed `c` (where `c!` is a reference and
// `c!.F` a writable field of the object), a non-nullable value local
// (`Mut(ref c.F)`), a chain that LEAVES the value through a class- or
// interface-typed member (`c!.Owner.Name` — §7.4's own key, borrowed from
// §9.4), §7.4's narrowed store (`if c <> null then c.F := v; end;`), and
// the plain READ `c!.F` — are base-green controls and live in
// `corpus-candidates/` (lane contract §7), not here.
//
// Every row below is RED on the base (the program compiles clean there) and
// GREEN with the fix.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::runAot;

namespace {

// The ISSUE'S OWN REPRO, verbatim (§22.3's `ref` argument over a component of
// a postfix `!` over a nullable value-type local). The record's member is a
// function value, exactly as the issue spells it.
const char* kReproRefValue =
    "module M; import System; "
    "record B1 "
    "  public F: (int) -> int := lambda(x: int) => x + 1; "
    "end B1; "
    "public class Program "
    "  public static method Mut(ref f: (int) -> int) "
    "    f := lambda(x: int) => x + 5; "
    "  end Mut; "
    "  public static method Main(): int "
    "    var c: B1? := new B1(); "
    "    Mut(ref c!.F); "
    "    Console.WriteLine(c!.F(1)); "
    "    return 0; "
    "  end Main; "
    "end Program;";

}  // namespace

// =============================================================================
// NEGATIVE — a `ref`/`out` argument naming a component of a postfix-`!` over
// a nullable VALUE local or parameter is a compile error (§22.3 / §17.8).
// =============================================================================

// §17.8 / §22.3: `ref c!.F` names no storage location. Pre-fix: the program
// compiled clean, ran, and printed the stale value `2` — the callee's write
// landed in a temporary.
BEZEL_TEST(postfix_bang_value_chain_10760,
           ref_to_component_of_postfix_bang_over_nullable_value_rejected) {
    auto r = runAot(kReproRefValue);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§22.3"));
    // §7.4's copy-out spelling is named, with the record's own type name and
    // the callee's own name.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "var p: B1 := c!"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "Mut(ref p.F)"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "c := p;"));
}

// §17.8 / §22.3: the same chain at an `out` argument. Pre-fix: compiled
// clean, ran, and printed the stale value `2`.
BEZEL_TEST(postfix_bang_value_chain_10760,
           out_to_component_of_postfix_bang_over_nullable_value_rejected) {
    auto r = runAot(
        "module M; import System; "
        "record B1 "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end B1; "
        "public class Program "
        "  public static method Mut(out f: (int) -> int) "
        "    f := lambda(x: int) => x + 5; "
        "  end Mut; "
        "  public static method Main(): int "
        "    var c: B1? := new B1(); "
        "    Mut(out c!.F); "
        "    Console.WriteLine(c!.F(1)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§22.3"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "Mut(out p.F)"));
}

// §17.8 / §22.3: the same shape over a PARAMETER of nullable value type
// (§7.4's narrowed-storage rule speaks of "a local or non-`ref` parameter").
// Pre-fix: compiled clean, ran, and printed the stale value `2`.
BEZEL_TEST(postfix_bang_value_chain_10760,
           ref_to_component_of_postfix_bang_over_nullable_value_parameter_rejected) {
    auto r = runAot(
        "module M; import System; "
        "record B1 "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end B1; "
        "public class Program "
        "  public static method Mut(ref f: (int) -> int) "
        "    f := lambda(x: int) => x + 5; "
        "  end Mut; "
        "  public static method Take(c: B1?): int "
        "    Mut(ref c!.F); "
        "    return c!.F(1); "
        "  end Take; "
        "  public static method Main(): int "
        "    Console.WriteLine(Take(new B1())); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§22.3"));
}

// §17.8 / §22.3: the chain may name a component of a NESTED record's value
// (`c!.Inner.F`) — the chain stays inside the value, so the write would land
// in the temporary just the same. Pre-fix: compiled clean, ran, and printed
// the stale value `2`.
BEZEL_TEST(postfix_bang_value_chain_10760,
           ref_to_nested_value_component_of_postfix_bang_rejected) {
    auto r = runAot(
        "module M; import System; "
        "record Inner "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end Inner; "
        "record B1 "
        "  public Inner: Inner := new Inner(); "
        "end B1; "
        "public class Program "
        "  public static method Mut(ref f: (int) -> int) "
        "    f := lambda(x: int) => x + 5; "
        "  end Mut; "
        "  public static method Main(): int "
        "    var c: B1? := new B1(); "
        "    Mut(ref c!.Inner.F); "
        "    Console.WriteLine(c!.Inner.F(1)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§22.3"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "p.Inner.F"));
}

// =============================================================================
// NEGATIVE — a plain store through a postfix-`!` chain over a nullable VALUE
// local is a compile error too (§17.6's assignable-location categories).
// =============================================================================

// §17.8 / §17.6 / §7.4: `c!.F := v` names a component of a temporary.
// Pre-fix: compiled clean, ran, and printed the stale value `2`.
BEZEL_TEST(postfix_bang_value_chain_10760,
           store_to_component_of_postfix_bang_over_nullable_value_rejected) {
    auto r = runAot(
        "module M; import System; "
        "record B1 "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end B1; "
        "public class Program "
        "  public static method Main(): int "
        "    var c: B1? := new B1(); "
        "    c!.F := lambda(x: int) => x + 5; "
        "    Console.WriteLine(c!.F(1)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.6"));
    // §7.4's narrow-first spelling is named.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "if c <> null then"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "c.F := v;"));
}

// §17.8 / §17.6: the compound-assignment spelling (§6.6's family) of the
// same store. Pre-fix: compiled clean, ran, and printed the stale value.
BEZEL_TEST(postfix_bang_value_chain_10760,
           compound_store_to_component_of_postfix_bang_rejected) {
    auto r = runAot(
        "module M; import System; "
        "record B1 "
        "  public N: int := 1; "
        "end B1; "
        "public class Program "
        "  public static method Main(): int "
        "    var c: B1? := new B1(); "
        "    c!.N += 5; "
        "    Console.WriteLine(c!.N); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.6"));
}

// §17.8 / §15.1.2 / §17.6: the store at an INLINE-ARRAY slot inside the
// value (`c!.Arr[0] := v`) — the slot is storage inside the array value, so
// the store lands in the temporary just the same. Pre-fix: compiled clean,
// ran, and printed the stale value `0`.
BEZEL_TEST(postfix_bang_value_chain_10760,
           store_to_inline_array_element_of_postfix_bang_rejected) {
    auto r = runAot(
        "module M; import System; "
        "record B1 "
        "  public Arr: [2]int := [0, 0]; "
        "end B1; "
        "public class Program "
        "  public static method Main(): int "
        "    var c: B1? := new B1(); "
        "    c!.Arr[0] := 7; "
        "    Console.WriteLine(c!.Arr[0]); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.6"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "c!.Arr[0]"));
}

// §17.8 / §17.6: the INCREMENT spelling (§17.6's own operand rule) of the
// same store. Pre-fix: compiled clean, ran, and printed the stale value.
BEZEL_TEST(postfix_bang_value_chain_10760,
           increment_of_component_of_postfix_bang_rejected) {
    auto r = runAot(
        "module M; import System; "
        "record B1 "
        "  public N: int := 1; "
        "end B1; "
        "public class Program "
        "  public static method Main(): int "
        "    var c: B1? := new B1(); "
        "    c!.N++; "
        "    Console.WriteLine(c!.N); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.6"));
}

// §17.8 / §22.3 / §7.4: the same shape over a `ref` PARAMETER of nullable
// value type. §7.4: "A `ref` parameter is never narrowed, so no chain from
// one of nullable value type names storage inside its value" — and the
// copy-out spelling the diagnostic names writes the whole value back through
// the reference (`c := p;`). Pre-fix: compiled clean, ran, and printed the
// stale value `2`.
BEZEL_TEST(postfix_bang_value_chain_10760,
           ref_to_component_of_postfix_bang_over_nullable_value_ref_parameter_rejected) {
    auto r = runAot(
        "module M; import System; "
        "record B1 "
        "  public F: (int) -> int := lambda(x: int) => x + 1; "
        "end B1; "
        "public class Program "
        "  public static method Mut(ref f: (int) -> int) "
        "    f := lambda(x: int) => x + 5; "
        "  end Mut; "
        "  public static method Take(ref c: B1?): int "
        "    Mut(ref c!.F); "
        "    return c!.F(1); "
        "  end Take; "
        "  public static method Main(): int "
        "    var c: B1? := new B1(); "
        "    Console.WriteLine(Take(ref c)); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§17.8"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "§22.3"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "var p: B1 := c!"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, "Mut(ref p.F)"));
}
