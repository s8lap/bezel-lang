// Ownership/§28.3 + stdlib §5 (#9374) — the §5 selector aggregation
// `Min<U>(selector)` / `Max<U>(selector)` whose SELECTOR REACHES the
// aggregation through a GENERIC METHOD'S PARAMETER, so a fresh-string selector
// is admitted and every projection leaks.
//
// THE SHAPE. stdlib §5 declares the selector aggregations as
//     public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//     public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
// and a GENERIC helper that forwards a selector to them is ordinary code:
//
//     static method H<T,U>(a: Array<T>, f: (T) -> U): U where U: IComparable<U>
//         => a.Max(f);
//
// §28.3's minting-selector gate (#1915) classifies the selector by its BODY,
// so it fires only where the selector is spelled out at the `Min`/`Max` call
// site — an INLINE lambda. In the generic shape the selector reaches the
// aggregation as the callee's PARAMETER, so the gate sees no lambda at the
// `Max` call and the laundering passes.
//
// WHY IT LEAKS. stdlib §5 ("Ownership at class-typed substitutions", v0.194)
// classifies the selector `Min<U>`/`Max<U>`'s result `U` as a receiver-sourced
// borrow: the aggregation takes NO disposal obligation on any projected value
// (the #1876 carve, re-enabled by #1901's result-type fix). The selector runs
// on EVERY element to find the extremum, so a selector that MINTS a fresh
// value per element hands a freshly-owned value into that borrow-typed result
// and NOTHING reclaims it — winner AND losers alike. Codegen cannot
// distinguish a minting projection from a receiver-sourced borrow (releasing
// the identity / field-borrow projections would free a value owned elsewhere),
// so the fix is in the ownership analysis: reject the launder at the selector
// (#1915), here at the INSTANTIATION, where the selector's body is visible
// again.
//
// THE FIX. The new check `checkMinMaxMintingSelectorThroughParam`
// (src/ownership/Ownership_Checks.cpp) runs at every call site: it finds the
// §5 `Min`/`Max` call in the CALLEE's own body, maps the callee's parameter to
// the argument at this call site, and rejects when that argument is an inline
// lambda that MINTS — the same predicate the #1915 gate uses, read at the one
// place where the selector is spelled out.
//
// SPEC: language spec §28.3 *Bare-type-parameter returns* (v0.194 — laundering
// a fresh owned value out through a borrow result), stdlib §5 (the selector
// `Min<U>`/`Max<U>` aggregations; "Ownership at class-typed substitutions").

#include <string>
#include <string_view>

#include "support/aot_support.hpp"   // runAot / runAotChecked — the AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The specific §28.3/§5 minting-Min/Max-selector launder diagnostic
// (distinguishes the intended reject from any incidental error). The needle
// is the #1915 gate's own — the generic form is refused THE SAME WAY.
bool saysMintingMinMax(const std::string& src) {
    auto r = runAot(src);
    if (!r.diagnostics.hasErrors()) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("`Min`/`Max` selector that mints") !=
            std::string::npos)
            return true;
    }
    return false;
}

// A `Box` that is `IComparable<Box>` so `Min<Box>`/`Max<Box>` typecheck, with
// a `V` field the value projection reads.
constexpr std::string_view kBox =
    "class Box: IComparable<Box> "
    "  private _v: int; "
    "  public constructor(v: int) _v := v; end constructor; "
    "  public method V(): int => _v; "
    "  public method CompareTo(other: Box): int return _v - other.V(); "
    "  end CompareTo; "
    "end Box; ";

// The GENERIC helper: a §5 selector aggregation reached through a PARAMETER.
// The selector's result type `U` is a bare type parameter, so the §28.3
// gate cannot classify the selector at the `Max` call inside this body.
constexpr std::string_view kGenericMax =
    "  static method H<T,U>(a: Array<T>, f: (T) -> U): U where U: IComparable<U> "
    "=> a.Max(f); ";
constexpr std::string_view kGenericMin =
    "  static method H<T,U>(a: Array<T>, f: (T) -> U): U where U: IComparable<U> "
    "=> a.Min(f); ";

}  // namespace

// ===========================================================================
// REJECT — the generic form of the §28.3 minting-selector launder.
// Red without the fix: the program compiles CLEAN and leaks every projection.
// ===========================================================================

// stdlib §5 / §28.3 (#9374): the issue's canonical repro — the generic
// `Max<U>` aggregation whose selector (spelled at the INSTANTIATION) MINTS a
// fresh string per element. Every projection leaks (the winner and the losers);
// the generic form must be refused the same way the concrete form is. Before
// the fix: compiled clean, leaked (70 B / 4 allocations for two elements under
// LSan).
BEZEL_TEST(minmax_minting_selector_type_param_9374,
           max_generic_selector_minting_string_rejected_spec_28_3) {
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kGenericMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(H(a, lambda(b) => \"s\" + b.V().ToString())); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_TRUE(saysMintingMinMax(src));
}

// stdlib §5 / §28.3 (#9374): the `Min` variant — the same laundering class
// through the `Min` aggregation. REJECTED.
BEZEL_TEST(minmax_minting_selector_type_param_9374,
           min_generic_selector_minting_string_rejected_spec_28_3) {
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kGenericMin) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(H(a, lambda(b) => \"s\" + b.V().ToString())); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_TRUE(saysMintingMinMax(src));
}

// stdlib §5 / §28.3 (#9374): the OTHER mint the predicate names — a selector
// that MINTS a fresh CLASS per element (`new Box(...)`) launders it out the
// same way (the projected value is a receiver-sourced borrow, so the fresh
// instance has no owner). REJECTED.
BEZEL_TEST(minmax_minting_selector_type_param_9374,
           max_generic_selector_minting_class_rejected_spec_28_3) {
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kGenericMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(H(a, lambda(b) => new Box(b.V())).V()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_TRUE(saysMintingMinMax(src));
}

// stdlib §5 / §28.3 (#9374): the generic helper instantiated TWICE — one
// instantiation projects a VALUE (admitted) and the other MINTS a fresh string
// (refused). The verdict is per instantiation: the minting one is rejected,
// and the admitting one is not the reason for the diagnostic. REJECTED.
BEZEL_TEST(minmax_minting_selector_type_param_9374,
           generic_instantiated_twice_minting_one_rejected_spec_28_3) {
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kGenericMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(H(a, lambda(b) => b.V())); "
        "    Console.WriteLine(H(a, lambda(b) => \"s\" + b.V().ToString())); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_TRUE(saysMintingMinMax(src));
}

// ===========================================================================
// BOUNDARY CONTROL — the admitting twin that a corpus case cannot express.
// Green on the base; RED under the plausible wrong fix this commit's body
// names (a fix that rejects EVERY generic `Min`/`Max` selector at the
// DECLARATION, whatever the selector's result type — which would refuse the
// value projection below). The 200-iteration loop is what makes the leak
// check a boundary control rather than a corpus case: one iteration hides a
// per-element leak under the sanitizer's noise.
// ===========================================================================

// stdlib §5 / §28.3 (#9374): the generic form instantiated at a VALUE
// selector result (`U = int`) — the selector projects a VALUE, which carries
// no disposal obligation and is never a mint. Admitted, and leak-free over 200
// iterations under the ASan/LSan net (the value projection's Max result is
// 9, the larger of 3 and 9; 200 iterations sum to 1800).
BEZEL_TEST(minmax_minting_selector_type_param_9374,
           generic_selector_value_projection_accepted_leakfree_spec_5) {
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kGenericMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    var total := 0; "
        "    var i := 0; "
        "    while i < 200 do "
        "      total := total + H(a, lambda(b) => b.V()); "
        "      i := i + 1; "
        "    end; "
        "    Console.WriteLine(total); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "1800\n");
}
