// Codegen — a NON-VIRTUAL method reference (and the INTERFACE method
// reference twin) at a FUNCTION-TYPE substitution of a generic member's BARE
// TYPE-PARAMETER result aborted with a closure over-release. Issue #10775.
//
// THE DEFECT. A member of a generic type whose declared result is that
// type's own bare type parameter:
//
//     public class Picker<T>
//       public method PickNV(a: T, b: T, c: bool): T
//         if c then return a; end;
//         return b;
//       end PickNV;
//     end Picker;
//
// is classified by §28.3's announcement table ROW 5 (a bare type parameter
// `T`, non-empty potential source set): "at class/interface substitutions a
// Borrow carrying the union of the contributing sources' liveness; at
// value/runtime-managed substitutions NO BORROW". A function type is
// runtime-managed (§28.9: "Function-typed values — values of any function type
// (T1, ..., Tn) -> R, regardless of whether they capture"), so at
// `T = () -> int` the result is NOT a borrow: §28.3's caller-side clause 3
// reads "At a value or runtime-managed instantiation the result is not a
// borrow", and §28.3's callee-side clause 1 reads "returning a parameter
// COPIES the value". The callee therefore OWNS a mint of that copy — the
// closure twin of fix #10494's string copy, which made the same member mint
// its copy at a `string` substitution.
//
// MEASURED on the base (r30-c1 @ e1a7a4e7d), `bezelc --sanitize=address`,
// over the 200 iterations of the issue's own repro:
//
//   bezel: fatal: refcount over-release (closure) — two releases for one
//   reference; terminating per §28.9
//
// (exit 134). The two releases are the function-value caller's release of
// the result it reads as the callee's +1, and the ORIGINAL owner's release
// of the same cell — the callee minted nothing, so the caller released a
// reference nobody had minted.
//
// THE SAME CONVENTION THE STRING TWIN FOLLOWS. §28.3's row 5 is read
// PRE-substitution ("a bare type parameter is never re-keyed by what a
// substitution makes it"), so the two rules that decide the shape — the
// DECLARED return type (a bare type parameter) and the SUBSTITUTED one (a
// function type) — are read by the callee's return site and by the caller's
// classification, and both sides read the SAME predicate
// (`mintedBareTypeParamResult`), so they cannot drift apart.
//
// ORACLES. `runAotChecked` — the AOT path, never the deprecated in-process
// JIT harness, and the ASan/LSan leg (a leak or an over-release fails the
// row). `r.ran == false` covers an abort AND a sanitizer report, so the
// rows assert the program's own exit code and its exact stdout as well.
//
// The rows below are RED on the base (the abort) and GREEN with the fix.
//
// SCOPE. The copy is taken of a PARAMETER (§28.3's clause 1), so a member
// that FORWARDS another generic member's result, or that APPLIES a
// function-typed parameter and returns the invocation's result, mints no
// second copy — rows 4 and 5 pin that half of the convention, and each of
// them also makes the issue's own method-reference call, so every row is
// RED on the base (the abort) and RED on a tip that mints the copy twice
// (the leak).

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor LeakSanitizer fired. `runAotChecked`
// reports an abort and any sanitizer report as `ran == false`.
void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoLeak(r);
}

// The shared arithmetic of the rows: `Mk(i)` is a closure over `i` whose
// capture string is `i.ToString() + "x"`, and the picked value is `Mk(i)` on
// the even iterations and `Mk(i + 1)` on the odd ones. The total over the 200
// iterations is the same in every row — only the way the value is REACHED
// differs (a method reference, an interface method reference, a direct call,
// or a local that outlives the statement).
const char kExpected[] = "20692\n";

// The method-reference row ALSO makes the DIRECT call to the same member, so
// the row pins BOTH halves of the convention in one program: the callee mints
// the copy (§28.3 clause 1) and the caller owns that one reference and
// releases it once. The direct call's own total is added to the reference
// call's, so the expected stdout is the doubled one.
const char kExpectedBoth[] = "41384\n";

// The issue's own repro, as a program the harness compiles: the member is a
// NON-VIRTUAL method of a generic class, the reference is formed from an
// instance (`var f := p.PickNV;`), and the call goes through the reference.
std::string methodRefProgram() {
    return "module M; "
           "import System; "
           "public class Picker<T> "
           "  public virtual method Pick(a: T, b: T, c: bool): T "
           "    if c then return a; end; "
           "    return b; "
           "  end Pick; "
           "  public method PickNV(a: T, b: T, c: bool): T "
           "    if c then return a; end; "
           "    return b; "
           "  end PickNV; "
           "end Picker; "
           "public class Program "
           "  static method Mk(i: int): () -> int "
           "    var s := i.ToString() + \"x\"; "
           "    return lambda() => i + s.Length; "
           "  end Mk; "
           "  static method Use(x: () -> int): int => x(); "
           "  static method Step(i: int): int "
           "    var acc := 0; "
           "    var p := new Picker<() -> int>(); "
           "    var f := p.PickNV; "
           "    var x := Mk(i); "
           "    acc := acc + Use(f(x, Mk(i + 1), i mod 2 = 0)); "
           "    acc := acc + Use(p.PickNV(x, Mk(i + 1), i mod 2 = 0)); "
           "    p.Dispose(); "
           "    return acc; "
           "  end Step; "
           "  public static method Main(): int "
           "    var tot := 0; "
           "    for var i in 0..<200 do tot := tot + Step(i); end; "
           "    Console.WriteLine(tot); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The INTERFACE twin of the same shape: the member is an INTERFACE member,
// the implementer is a generic class, and the reference is formed from the
// interface-typed view (`var q: IPick<() -> int> := p; var f := q.Pick;`).
std::string interfaceMethodRefProgram() {
    return "module M; "
           "import System; "
           "public interface IPick<T> "
           "  method Pick(a: T, b: T, c: bool): T; "
           "end IPick; "
           "public class Picker<T>: IPick<T> "
           "  public method Pick(a: T, b: T, c: bool): T "
           "    if c then return a; end; "
           "    return b; "
           "  end Pick; "
           "end Picker; "
           "public class Program "
           "  static method Mk(i: int): () -> int "
           "    var s := i.ToString() + \"x\"; "
           "    return lambda() => i + s.Length; "
           "  end Mk; "
           "  static method Use(x: () -> int): int => x(); "
           "  static method Step(i: int): int "
           "    var acc := 0; "
           "    var p := new Picker<() -> int>(); "
           "    var q: IPick<() -> int> := p; "
           "    var f := q.Pick; "
           "    var x := Mk(i); "
           "    acc := acc + Use(f(x, Mk(i + 1), i mod 2 = 0)); "
           "    p.Dispose(); "
           "    return acc; "
           "  end Step; "
           "  public static method Main(): int "
           "    var tot := 0; "
           "    for var i in 0..<200 do tot := tot + Step(i); end; "
           "    Console.WriteLine(tot); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// The method-reference result BOUND TO A LOCAL: the value must own a
// reference of its own, because the cell it was picked from (the call's
// argument temporary) dies at the end of the statement that formed it.
std::string methodRefLocalProgram() {
    return "module M; "
           "import System; "
           "public class Picker<T> "
           "  public method PickNV(a: T, b: T, c: bool): T "
           "    if c then return a; end; "
           "    return b; "
           "  end PickNV; "
           "end Picker; "
           "public class Program "
           "  static method Mk(i: int): () -> int "
           "    var s := i.ToString() + \"x\"; "
           "    return lambda() => i + s.Length; "
           "  end Mk; "
           "  static method Use(x: () -> int): int => x(); "
           "  static method Step(i: int): int "
           "    var acc := 0; "
           "    var p := new Picker<() -> int>(); "
           "    var f := p.PickNV; "
           "    var x := Mk(i); "
           "    var g := f(x, Mk(i + 1), i mod 2 = 0); "
           "    acc := acc + Use(g); "
           "    p.Dispose(); "
           "    return acc; "
           "  end Step; "
           "  public static method Main(): int "
           "    var tot := 0; "
           "    for var i in 0..<200 do tot := tot + Step(i); end; "
           "    Console.WriteLine(tot); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// ── Row 4 (§28.3 row 5 / clause 1 / §28.9): the FORWARDING shapes. A generic
// member of a generic class whose declared result is that class's own bare
// type parameter, returning ANOTHER generic member's bare-type-parameter
// result:
//
//     public class Wrap<U>
//       private owned p: Picker<U>;
//       public method RunBlock(a: U, b: U, c: bool): U
//         return p.PickNV(a, b, c);
//       end RunBlock;
//       public method RunArrow(a: U, b: U, c: bool): U => p.PickNV(a, b, c);
//       public method RunLocal(a: U, b: U, c: bool): U
//         var r := p.PickNV(a, b, c);
//         return r;
//       end RunLocal;
//     end Wrap;
//
// The forwarded call's result is ITSELF the +1 the inner callee minted
// (§28.3 row 5: at a runtime-managed substitution the result is not a borrow),
// so the forwarding member must not mint a SECOND copy of it — the copy is
// taken of a PARAMETER (callee-side clause 1: "returning a parameter COPIES
// the value"), and a returned call result is not a parameter. The row also
// makes the issue's own method-reference call, so the row is RED on the base
// (the abort) and pins the callee/caller agreement on BOTH shapes at once.
//
// RED on the round-1 tip (the copy minted twice): ASan/LSan, 25692 B / 1200
// allocations over the 200 iterations.
std::string forwardingProgram() {
    return "module M; "
           "import System; "
           "public class Picker<T> "
           "  public method PickNV(a: T, b: T, c: bool): T "
           "    if c then return a; end; "
           "    return b; "
           "  end PickNV; "
           "end Picker; "
           "public class Wrap<U> "
           "  private owned p: Picker<U>; "
           "  public constructor() p := new Picker<U>(); end; "
           "  public method RunBlock(a: U, b: U, c: bool): U "
           "    return p.PickNV(a, b, c); "
           "  end RunBlock; "
           "  public method RunArrow(a: U, b: U, c: bool): U => p.PickNV(a, b, c); "
           "  public method RunLocal(a: U, b: U, c: bool): U "
           "    var r := p.PickNV(a, b, c); "
           "    return r; "
           "  end RunLocal; "
           "end Wrap; "
           "public class Program "
           "  static method Mk(i: int): () -> int "
           "    var s := i.ToString() + \"x\"; "
           "    return lambda() => i + s.Length; "
           "  end Mk; "
           "  static method Use(x: () -> int): int => x(); "
           "  static method Step(i: int): int "
           "    var acc := 0; "
           "    var p := new Picker<() -> int>(); "
           "    var x := Mk(i); "
           "    var y := Mk(i + 1); "
           "    var c := i mod 2 = 0; "
           "    var w := new Wrap<() -> int>(); "
           "    acc := acc + Use(w.RunBlock(x, y, c)); "
           "    acc := acc + Use(w.RunArrow(x, y, c)); "
           "    acc := acc + Use(w.RunLocal(x, y, c)); "
           "    var f := p.PickNV; "
           "    acc := acc + Use(f(x, y, c)); "
           "    w.Dispose(); "
           "    p.Dispose(); "
           "    return acc; "
           "  end Step; "
           "  public static method Main(): int "
           "    var tot := 0; "
           "    for var i in 0..<200 do tot := tot + Step(i); end; "
           "    Console.WriteLine(tot); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// ── Row 5 (§28.3 row 5 / clause 1 / §27.5 / §28.9): the FUNCTION-VALUE
// APPLICATION shape. A generic member whose declared result is that class's
// own bare type parameter, applying a FUNCTION-TYPED PARAMETER and returning
// its result:
//
//     public class Caller<T>
//       public method Run(g: (T, T, bool) -> T, a: T, b: T, c: bool): T
//         return g(a, b, c);
//       end Run;
//       public method RunArrow(g: (T, T, bool) -> T, a: T, b: T, c: bool): T => g(a, b, c);
//     end Caller;
//
// The invocation's result is the +1 the invoked value's body minted (§27.5 /
// §28.9), so the applying member must not mint a SECOND copy of it — the same
// clause-1 reading as row 4. The row also makes the issue's own
// method-reference call, so it is RED on the base (the abort).
//
// RED on the round-1 tip (the copy minted twice): ASan/LSan, 25692 B / 1200
// allocations over the 200 iterations.
std::string functionValueApplicationProgram() {
    return "module M; "
           "import System; "
           "public class Picker<T> "
           "  public method PickNV(a: T, b: T, c: bool): T "
           "    if c then return a; end; "
           "    return b; "
           "  end PickNV; "
           "end Picker; "
           "public class Caller<T> "
           "  public method Run(g: (T, T, bool) -> T, a: T, b: T, c: bool): T "
           "    return g(a, b, c); "
           "  end Run; "
           "  public method RunArrow(g: (T, T, bool) -> T, a: T, b: T, c: bool): T => g(a, b, c); "
           "end Caller; "
           "public class Program "
           "  static method Mk(i: int): () -> int "
           "    var s := i.ToString() + \"x\"; "
           "    return lambda() => i + s.Length; "
           "  end Mk; "
           "  static method Use(x: () -> int): int => x(); "
           "  static method Step(i: int): int "
           "    var acc := 0; "
           "    var p := new Picker<() -> int>(); "
           "    var x := Mk(i); "
           "    var y := Mk(i + 1); "
           "    var c := i mod 2 = 0; "
           "    var cl := new Caller<() -> int>(); "
           "    acc := acc + Use(cl.Run(p.PickNV, x, y, c)); "
           "    acc := acc + Use(cl.RunArrow(p.PickNV, x, y, c)); "
           "    var f := p.PickNV; "
           "    acc := acc + Use(f(x, y, c)); "
           "    cl.Dispose(); "
           "    p.Dispose(); "
           "    return acc; "
           "  end Step; "
           "  public static method Main(): int "
           "    var tot := 0; "
           "    for var i in 0..<200 do tot := tot + Step(i); end; "
           "    Console.WriteLine(tot); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// ── Row 1 (§28.3 row 5 / clause 1 / clause 3 / §28.9): the ISSUE'S OWN REPRO.
// A NON-VIRTUAL method of a generic class, referenced from an instance and
// invoked through the reference, at `T = () -> int`. The program ALSO calls the
// same member DIRECTLY, so the row pins the callee's copy and the caller's
// transfer together (the direct call's half is what a caller-side claim
// without a matching callee mint leaks).
//
// RED on the base: "bezel: fatal: refcount over-release (closure) — two
// releases for one reference; terminating per §28.9" (exit 134).
BEZEL_TEST(methodref_generic_fn_substitution_overrelease_10775,
           nonvirtual_method_reference_at_a_fn_substitution_releases_the_callers_copy_once_spec_28_3) {
    auto r = runAotChecked(methodRefProgram());
    expectClean(r, 0, kExpectedBoth);
}

// ── Row 2 (§28.3 row 5 / §14.2 / §28.9): the INTERFACE method reference
// twin. The member is reached through the INTERFACE SLOT, so the caller
// cannot know which implementer runs behind it — the callee is the only
// place that can mint the copy uniformly.
//
// RED on the base: the same abort.
BEZEL_TEST(methodref_generic_fn_substitution_overrelease_10775,
           interface_method_reference_at_a_fn_substitution_releases_the_callers_copy_once_spec_28_3) {
    auto r = runAotChecked(interfaceMethodRefProgram());
    expectClean(r, 0, kExpected);
}

// ── Row 3 (§28.3 row 5 / §28.9): the method-reference result BOUND TO A
// LOCAL. The local outlives the statement that formed the result, so it must
// own a reference of its own — the +1 the callee minted.
//
// RED on the base: the same abort.
BEZEL_TEST(methodref_generic_fn_substitution_overrelease_10775,
           method_reference_result_bound_to_a_local_owns_its_own_reference_spec_28_9) {
    auto r = runAotChecked(methodRefLocalProgram());
    expectClean(r, 0, kExpected);
}

// ── Row 4 (§28.3 row 5 / clause 1 / §28.9): the FORWARDING shapes — a
// generic member forwarding ANOTHER generic member's bare-type-parameter
// result (block, arrow and local-then-return bodies). The forwarded result is
// already the +1 the inner callee minted, so the forwarding member must not
// mint a second copy.
//
// RED on the base: the issue's own method-reference call aborts (exit 134).
// RED on the round-1 tip: the second copy leaks (25692 B / 1200 allocations).
BEZEL_TEST(methodref_generic_fn_substitution_overrelease_10775,
           forwarding_a_generic_members_copied_result_does_not_mint_a_second_copy_spec_28_3) {
    auto r = runAotChecked(forwardingProgram());
    expectClean(r, 0, "82768\n");
}

// ── Row 5 (§28.3 row 5 / clause 1 / §27.5 / §28.9): the FUNCTION-VALUE
// APPLICATION shapes — a generic member applying a function-typed parameter
// and returning its result (block and arrow bodies). The invocation's result
// is already the +1 the invoked value's body minted.
//
// RED on the base: the issue's own method-reference call aborts (exit 134).
// RED on the round-1 tip: the second copy leaks (25692 B / 1200 allocations).
BEZEL_TEST(methodref_generic_fn_substitution_overrelease_10775,
           applying_a_function_value_and_returning_its_result_mints_no_second_copy_spec_28_3) {
    auto r = runAotChecked(functionValueApplicationProgram());
    expectClean(r, 0, "62076\n");
}

}  // namespace
