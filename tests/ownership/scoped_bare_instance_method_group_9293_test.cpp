// fix #9293 (§28.14 "Scoped callback parameters: storage-bounded capture",
// v0.361; §27.6 "Method references", v0.361) — a BARE instance method group
// at a `scoped` ctor parameter.
//
// THE DEFECT. §28.14 admits a capture-bearing argument at a `scoped`
// parameter only when the call's BOUNDING OBJECT resolves to a `using var`
// local or to `this`:
//
//   "A closure argument capturing locals or parameters is admitted iff the
//    bounding object resolves to one of: a `using var`/`await using var`
//    local `L` … or **`this`** (per forms 3/4 …) where every captured source
//    is `this` itself or a value whose borrow provably originates from
//    `this` … A bounding object that is none of the admitted resolutions — a
//    plain expression, a parameter, a returned value that reaches no admitted
//    slot — admits no capture-bearing arguments (capture-free callbacks are
//    always admitted)."
//
// The BARE spelling of an enclosing-type instance method forms the SAME
// function value as the qualified spelling: §27.6 — "instance methods (the
// instance is captured at formation — by reference for class- or
// interface-typed receivers …)" — and §2.7's bare-name lookup finds the
// enclosing type's own member, so the receiver is the implicit `this`. The
// two spellings are therefore ONE function value and must receive ONE
// admission verdict. They did not:
//
//   `return new H(this.Get);`  REJECTED — "a capture-bearing closure is not
//                                admitted here: the call's bounding object
//                                does not resolve to a `using var`/`await
//                                using var` local or to `this` (§28.14 …)"
//   `return new H(Get);`       ACCEPTED — no diagnostic at all.
//
// The `return`ed construction has no bounding object (form 1's constructed
// object "reaches no admitted slot"), so the capture-bearing argument must be
// rejected — the qualified spelling's verdict. The bare spelling slipped
// through because the caller-side admission's capture enumeration saw the
// qualified spelling's receiver (`this`) and had no arm for the bare one.
//
// THE ROOT CAUSE. `MethodOwnership::checkScopedAdmission`
// (src/ownership/Ownership_Checks.cpp) — the argument-form dispatch's
// bare-`IdentifierExpr` arm read a `MethodSymbol` and returned
// unconditionally:
//
//     // Bare method reference. A static method captures nothing; an
//     // instance method captures `this` (which outlives every local).
//     (void)ms;
//     return;
//
// The capture's lifetime is not what admits the argument — the BOUNDING
// OBJECT is — so the arm skipped the whole admission.
//
// THE FIX. The arm now distinguishes the two cases the comment conflated:
// a STATIC method group captures nothing ("capture-free callbacks are always
// admitted", §28.14) and is still admitted wherever it is passed; an
// INSTANCE one captures the implicit `this` and is judged by the same
// bounding-object resolution the qualified spelling reaches — so the two
// spellings agree at every bounding shape:
//
//   `return new H(Get);`        REJECTED  (was ACCEPTED)
//   `return new H(this.Get);`   REJECTED  (unchanged)
//   `using var h := new H(Get);`         ADMITTED (unchanged)
//   `new H(Get);` where `Get` is STATIC  ADMITTED (unchanged)
//
// ORACLE. `runAot` — the shipping AOT path (the whole front-end, the
// ownership pass included). The row asserts the REJECTION and the §28.14
// diagnostic that states it; on the pre-fix tree the program COMPILES and
// RUNS (printing `5`), so the row is red there — the shape the issue
// describes, pinned.
//
// The MUST-STILL-ADMIT shapes (the `using var` bound, the static group) are
// NOT rows here: they are green on the base, so they pin nothing. They are
// left as conformance-corpus candidates under the lane's
// `probes/corpus-candidates/` directory.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's literal repro (#9293): a `scoped` ctor parameter on a holder
// class, and a factory method that hands it the BARE instance method group of
// the enclosing type — the same function value `this.Get` forms.
const char kRepro[] =
    "module M; "
    "public class H "
    "  private scoped cb: () -> int; "
    "  public constructor(scoped f: () -> int) this.cb := f; end constructor; "
    "  public method Run(): int => cb(); "
    "end H; "
    "public class P "
    "  public method Get(): int => 5; "
    "  public method Make(): owned H "
    "    return new H(Get); "
    "  end Make; "
    "  public static method Main(): int "
    "    var p := new P(); "
    "    using var h := p.Make(); "
    "    Console.WriteLine(h.Run()); "
    "    return 0; "
    "  end Main; "
    "end P;";

bool diagContains(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

}  // namespace

// §28.14 (v0.361): the bare instance method group is a capture-bearing
// argument (§27.6 — the instance is captured at formation) at a `scoped`
// parameter, and the `return`ed construction resolves no bounding object —
// so it is rejected, exactly as the qualified `this.Get` spelling is.
BEZEL_TEST(scoped_bare_instance_method_group_9293,
           bare_instance_method_group_at_scoped_ctor_param_rejected) {
    JitResult r = runAot(kRepro);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "a capture-bearing closure is not admitted here"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§28.14"));
}
