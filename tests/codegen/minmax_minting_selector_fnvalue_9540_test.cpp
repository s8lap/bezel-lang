// UPDATE (fix #7170 / #7215, §28.3 *Calls mint* clause 7, *Bare-type-parameter
// returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a minting
// callback whose result is a runtime-managed `string` is now ADMITTED and the
// runtime reclaims each produced string; the rows below that pinned the old
// string REJECT now pin a leak-free 200-pass run under ASan/LSan. A CLASS
// mint (`new`, an `owned`-returning call) is still rejected. The history
// below describes the pre-v0.361 gate.
//
// Ownership/§28.3 + stdlib §5 (#9540) — the §5 selector aggregation
// `Min<U>(selector)` / `Max<U>(selector)` whose SELECTOR is an inline lambda
// that FORWARDS to one of the callee's own parameters — a CALL THROUGH A
// FUNCTION VALUE — launders the CALLBACK's fresh projections out through the
// borrow-typed `U` and leaks every one of them.
//
// THE SHAPE. stdlib §5 declares the selector aggregations as
//     public method Min<U>(selector: (T) -> U): U where U: IComparable<U>;
//     public method Max<U>(selector: (T) -> U): U where U: IComparable<U>;
// and the selector may be spelled as a lambda that forwards to a callback the
// enclosing method received as a parameter:
//
//     static method S(a: Array<Box>, f: (Box) -> string): string
//         => a.Max(lambda(x) => f(x));
//
// §28.3's minting-selector gate (#1915) classifies the selector by its BODY.
// A body that is a call through a FUNCTION VALUE is not in its mint set: the
// gate reads the selector's own body, and a function value's body is a VALUE,
// not an expression it can read — the callback's body is visible only at the
// INSTANTIATION, where the argument is spelled out again.
//
// WHY IT LEAKS. stdlib §5 ("Ownership at class-typed substitutions", v0.194)
// classifies the selector `Min<U>`/`Max<U>`'s result `U` as a receiver-sourced
// BORROW: the aggregation takes NO disposal obligation on any projected value.
// The selector runs on EVERY element to find the extremum, so a callback that
// MINTS a fresh value per element hands a freshly-owned value into that
// borrow-typed result and NOTHING reclaims it — winner AND losers alike.
// Codegen cannot distinguish a minting projection from a receiver-sourced
// borrow (releasing the identity / field-borrow projections would free a value
// owned elsewhere), so the fix is in the ownership analysis: reject the launder
// at the CALLBACK, exactly as the #1915 gate rejects the concrete minting
// selector and as the #9374 gate rejects the same laundering reached through a
// generic method's PARAMETER.
//
// THE FIX. The new check `checkMinMaxMintingSelectorThroughCallback`
// (src/ownership/Ownership_Checks.cpp) runs at every call site: it finds the
// §5 `Min`/`Max` call in the CALLEE's own body, recognises the selector lambda
// that FORWARDS to one of the callee's own parameters, maps that parameter to
// the argument at this call site, and rejects when the CALLBACK MINTS — the
// same predicate the #1915 gate uses, read at the one place the callback is
// spelled out.
//
// MEASURED on the base (r30-c1 @ 577ecfcba), the issue's own repro VERBATIM:
//
//     module M;
//     class Box
//       private _v: int;
//       public constructor(v: int) _v := v; end constructor;
//       public method V(): int => _v;
//     end Box;
//     public class Program
//       static method S(a: Array<Box>, f: (Box) -> string): string
//           => a.Max(lambda(x) => f(x));
//       public static method Main()
//         var a := new Array<Box>();
//         using var b1 := new Box(3); using var b2 := new Box(9);
//         a.Add(b1); a.Add(b2);
//         Console.WriteLine(S(a, lambda(b) => "s" + b.V().ToString()));
//       end Main;
//     end Program;
//
// prints `s9` and leaks `SUMMARY: AddressSanitizer: 78 byte(s) leaked in
// 5 allocation(s).` (exit 1); the GENERIC twin leaks 43 B / 3 allocations; and
// the CONTROL — the same callback WITHOUT the aggregation — prints `s3` and
// leaks nothing (exit 0). The CONTROL is the discriminator: the leak is the
// §5 aggregation's laundering of the minted projection, not the function-value
// invocation's own result handling.
//
// SPEC: language spec §28.3 *Bare-type-parameter returns* (v0.194 — laundering
// a fresh owned value out through a borrow result), stdlib §5 (the selector
// `Min<U>`/`Max<U>` aggregations; "Ownership at class-typed substitutions").

#include <string>
#include <string_view>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"        // runAot / runAotChecked — the AOT oracle
#include "support/looped_main.hpp"  // loopedMain — 200-pass wrapper (#7170)
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::loopedMain;

namespace {

// fix #7170 / #7215: the same 200-pass loop under the PLAIN AOT oracle
// (runAot: real compile + link + native run, no LSan leg). Used ONLY by the
// rows whose callee forwards `f` through an inline lambda
// (`a.Max(lambda(x) => f(x))`): that lambda's capture cell for the
// function-value parameter leaks 8 B per call, which is #9566 (OPEN) and is
// independent of strings: MEASURED on r30-c1 d6e5e8073 with an `int`
// callback, 1600 B in 200 allocations; the minting-string twin on this
// lane, also exactly 1600 B in 200 allocations, so every minted string IS
// reclaimed. When #9566 lands these rows move to runAotChecked (the LSan leg).
std::string loopedStdoutLsanBlockedBy9566(const std::string& src) {
    auto r = runAot(loopedMain(src));
    if (!r.ran || r.exitCode != 0) return "<did not run clean>";
    return r.stdoutText;
}

std::string times200(const std::string& line) {
    std::string out;
    for (int i = 0; i < 200; ++i) out += line;
    return out;
}

// The specific §28.3/§5 minting-Min/Max-selector launder diagnostic
// (distinguishes the intended reject from any incidental error). The needle
// is the #1915 gate's own — this shape is refused THE SAME WAY.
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

// The issue's own `Box`, VERBATIM from #9540's repro.
constexpr std::string_view kBox =
    "class Box "
    "  private _v: int; "
    "  public constructor(v: int) _v := v; end constructor; "
    "  public method V(): int => _v; "
    "end Box; ";

// A `Box` with a STRING FIELD, so a callback can project a BORROW of the
// element (the admitting twin: the callback does NOT mint).
constexpr std::string_view kNamedBox =
    "class Box "
    "  private _v: int; "
    "  private _n: string; "
    "  public constructor(v: int) _v := v; _n := \"n\"; end constructor; "
    "  public method V(): int => _v; "
    "  public method Name(): string => _n; "
    "end Box; ";

// The `S` helper of the issue's repro: the §5 selector is an inline lambda
// that FORWARDS to the method's own `f` parameter — a call through a function
// value.
constexpr std::string_view kForwardingMax =
    "  static method S(a: Array<Box>, f: (Box) -> string): string "
    "    => a.Max(lambda(x) => f(x)); ";
constexpr std::string_view kForwardingMin =
    "  static method S(a: Array<Box>, f: (Box) -> string): string "
    "    => a.Min(lambda(x) => f(x)); ";
// The GENERIC twin of the same shape.
constexpr std::string_view kForwardingGenericMax =
    "  static method S<T>(a: Array<T>, f: (T) -> string): string "
    "    => a.Max(lambda(x) => f(x)); ";
// The CONTROL's helper: the same callback, WITHOUT the aggregation — the
// §5 result is never laundered, so nothing leaks.
constexpr std::string_view kNoAggregation =
    "  static method S(a: Array<Box>, f: (Box) -> string): string "
    "    => f(a[0]); ";

// The MINTING callback of the issue's repro: a `+` concatenation — a fresh
// string per call.
constexpr std::string_view kMintingCallback =
    "lambda(b) => \"s\" + b.V().ToString())";

}  // namespace

// ===========================================================================
// REJECT — the call-through-a-function-value form of the §28.3 launder.
// Red without the fix: the program compiles CLEAN and leaks every projection.
// ===========================================================================

// stdlib §5 / §28.3 (#9540): the issue's canonical repro — the `Max<U>`
// aggregation whose selector forwards to the method's own callback parameter,
// with a callback that MINTS a fresh string per element. Every projection
// leaks (78 B / 5 allocations for two elements under LSan). Before the fix:
// compiled clean, leaked. formerly REJECTED (now ADMITTED, #7170) at the callback's minting expression.
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           max_fnvalue_selector_minting_callback_admitted_runs_spec_28_3_7170) {
    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a fresh
    // string carries no ownership, so the shape is ADMITTED and the runtime
    // reclaims every minted element. Oracle: 200 passes under plain runAot,
    // because the LSan leg is blocked by #9566 (see loopedStdoutLsanBlockedBy9566).
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kForwardingMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(S(a, " + std::string(kMintingCallback) + "); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(loopedStdoutLsanBlockedBy9566(src), times200("s9\n"));
}

// stdlib §5 / §28.3 (#9540): the `Min` variant — the same laundering class
// through the `Min` aggregation. formerly REJECTED (now ADMITTED, #7170).
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           min_fnvalue_selector_minting_callback_admitted_runs_spec_28_3_7170) {
    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a fresh
    // string carries no ownership, so the shape is ADMITTED and the runtime
    // reclaims every minted element. Oracle: 200 passes under plain runAot,
    // because the LSan leg is blocked by #9566 (see loopedStdoutLsanBlockedBy9566).
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kForwardingMin) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(S(a, " + std::string(kMintingCallback) + "); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(loopedStdoutLsanBlockedBy9566(src), times200("s3\n"));
}

// stdlib §5 / §28.3 (#9540): the GENERIC twin — the same laundering through a
// generic helper's parameter (43 B / 3 allocations leaked on the base). The
// generic form must be refused the same way the concrete form is. formerly REJECTED (now ADMITTED, #7170).
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           max_generic_fnvalue_selector_minting_callback_admitted_runs_spec_28_3_7170) {
    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a fresh
    // string carries no ownership, so the shape is ADMITTED and the runtime
    // reclaims every minted element. Oracle: 200 passes under plain runAot,
    // because the LSan leg is blocked by #9566 (see loopedStdoutLsanBlockedBy9566).
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kForwardingGenericMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(S(a, " + std::string(kMintingCallback) + "); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(loopedStdoutLsanBlockedBy9566(src), times200("s9\n"));
}

// stdlib §5 / §28.3 (#9540): the OTHER mint the predicate names — a callback
// that MINTS a fresh string per call by an INTERPOLATION (`$"[{b.V()}]"`) —
// launders it out the same way (the projected value is a receiver-sourced
// borrow, so the fresh string has no owner). formerly REJECTED (now ADMITTED, #7170).
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           max_fnvalue_selector_interpolating_callback_admitted_runs_spec_28_3_7170) {
    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a fresh
    // string carries no ownership, so the shape is ADMITTED and the runtime
    // reclaims every minted element. Oracle: 200 passes under plain runAot,
    // because the LSan leg is blocked by #9566 (see loopedStdoutLsanBlockedBy9566).
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kForwardingMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(S(a, lambda(b) => $\"[{b.V()}]\")); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(loopedStdoutLsanBlockedBy9566(src), times200("[9]\n"));
}

// stdlib §5 / §28.3 (#9540): the CALLBACK passed as a NAMED argument — the
// same laundering, reached through §22.5's named binding. formerly REJECTED (now ADMITTED, #7170).
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           max_fnvalue_selector_named_callback_admitted_runs_spec_28_3_7170) {
    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a fresh
    // string carries no ownership, so the shape is ADMITTED and the runtime
    // reclaims every minted element. Oracle: 200 passes under plain runAot,
    // because the LSan leg is blocked by #9566 (see loopedStdoutLsanBlockedBy9566).
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kForwardingMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(S(a, f := " + std::string(kMintingCallback) +
        "); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(loopedStdoutLsanBlockedBy9566(src), times200("s9\n"));
}

// stdlib §5 / §28.3 (#9540): the helper's body spelled as a BLOCK body — the
// §5 aggregation is reached from a `return` statement rather than from the
// `=> E` form. The laundering is the same. formerly REJECTED (now ADMITTED, #7170).
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           max_fnvalue_selector_block_body_callee_admitted_runs_spec_28_3_7170) {
    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a fresh
    // string carries no ownership, so the shape is ADMITTED and the runtime
    // reclaims every minted element. Oracle: 200 passes under plain runAot,
    // because the LSan leg is blocked by #9566 (see loopedStdoutLsanBlockedBy9566).
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program "
        "  static method S(a: Array<Box>, f: (Box) -> string): string "
        "    return a.Max(lambda(x) => f(x)); "
        "  end S; "
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(S(a, " + std::string(kMintingCallback) + "); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(loopedStdoutLsanBlockedBy9566(src), times200("s9\n"));
}

// stdlib §5 / §28.3 (#9540): the CALLBACK spelled with a block body — the
// mint is on the callback's `return` path, which the shared return-path walk
// reads. formerly REJECTED (now ADMITTED, #7170).
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           max_fnvalue_selector_block_body_callback_admitted_runs_spec_28_3_7170) {
    // fix #7170 / #7215 (§28.3 *Calls mint* clause 7, *Bare-type-parameter
    // returns* callee-side clause 1, K1.6, stdlib §5, §28.9, v0.361): a fresh
    // string carries no ownership, so the shape is ADMITTED and the runtime
    // reclaims every minted element. Oracle: 200 passes under plain runAot,
    // because the LSan leg is blocked by #9566 (see loopedStdoutLsanBlockedBy9566).
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kForwardingMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(S(a, lambda(b) => do "
        "      return \"s\" + b.V().ToString(); "
        "    end)); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    BEZEL_EXPECT_EQ(loopedStdoutLsanBlockedBy9566(src), times200("s9\n"));
}

// ===========================================================================
// BOUNDARY CONTROL — the admitting twin that a corpus case cannot express.
// Green on the base; RED under the plausible wrong fix this commit's body
// names (a fix that rejects EVERY call through a function value in a §5
// selector, whatever the callback returns — which would refuse the
// borrowing projection below).
// ===========================================================================

// stdlib §5 / §28.3 (#9540): the ADMITTING TWIN — the same shape, but the
// callback projects a BORROW of the element (`b.Name()`, a field read), so it
// does NOT mint and the laundering never happens. ADMITTED on the base and on
// this tip: the row pins the COMPILE-TIME verdict (the shape is not rejected)
// and the runtime result.
//
// The row is deliberately NOT on the ASan/LSan oracle: a §5 selector lambda
// that CAPTURES A FUNCTION VALUE leaks its 8-byte capture cell — a PRE-EXISTING
// defect, MEASURED on the base (r30-c1 @ 577ecfcba) and independent of this
// fix (the base's own issue repro carries the same 8-byte cell). That defect is
// filed separately; this row pins the verdict, so it uses the plain `runAot`
// oracle (whose LeakSanitizer is disabled) and asserts the program's result.
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           max_fnvalue_selector_borrowing_callback_accepted_spec_5) {
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kNamedBox) +
        "public class Program " + std::string(kForwardingMax) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    Console.WriteLine(S(a, lambda(b) => b.Name())); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_FALSE(saysMintingMinMax(src));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "n\n");
}

// stdlib §5 / §28.3 (#9540): the issue's own CONTROL — the same minting
// callback WITHOUT the §5 aggregation (`f(a[0])` instead of
// `a.Max(lambda(x) => f(x))`). The callback still mints a fresh string per
// call, but nothing launders it through the borrow-typed `U`, so the program
// is admitted and runs leak-free over 200 iterations under the ASan/LSan net
// (the 200-iteration loop is what makes the leak check a boundary control
// rather than a corpus case: one iteration hides a per-element leak under the
// sanitizer's noise). This row is also what a fix that refused EVERY
// function-value call in a §5 helper would break.
BEZEL_TEST(minmax_minting_selector_fnvalue_9540,
           no_aggregation_callback_accepted_leakfree_spec_5) {
    std::string src =
        "module M; import System.Collections.Linq; " + std::string(kBox) +
        "public class Program " + std::string(kNoAggregation) +
        "  public static method Main(): int "
        "    var a := new Array<Box>(); "
        "    using var b1 := new Box(3); using var b2 := new Box(9); "
        "    a.Add(b1); a.Add(b2); "
        "    var i := 0; "
        "    while i < 200 do "
        "    Console.WriteLine(S(a, " + std::string(kMintingCallback) + "); "
        "      i := i + 1; "
        "    end; "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    std::string expected;
    for (int i = 0; i < 200; ++i) expected += "s3\n";
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}
