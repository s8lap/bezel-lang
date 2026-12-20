// Regression test for issue #10816 — the CROSS-MODULE dispatch of a
// §11.2-widened implementation read its argument from the WRONG BYTES, so the
// implementation saw a garbage value instead of the caller's.
//
// THE RULE (§11.2 rule 1, v0.363): "An implementation may declare a parameter
// as `T?` where the interface requires `T` (the implementation accepts more
// inputs than the interface promises to pass)." The implementation is the
// member the dispatch runs (§12: dispatch runs the most-derived
// implementation), so it must receive the argument's VALUE.
//
// THE SLOT'S ABI. An itable slot's ABI is the INTERFACE's obligation ABI —
// the ABI every dispatch site types its call against
// (`ensureNullableWideningThunk`'s own contract: "The thunk has the
// interface's ABI and wraps each widened argument (T -> {i8 1, T}) before
// forwarding to the impl body"). The SHARED itable honours that: its slot
// holds the §11.2 widening thunk. So does a per-CLASS-instantiation itable
// built in the SAME module as the implementation (#10815's
// `buildItableSlotAbiBridge`).
//
// THE DEFECT. The implementation lived in the EXPORTED module, so the
// importing module built its OWN per-instantiation itable for the imported
// generic class (`buildImportedGenericVtable`) and installed the EXPORTED
// implementation body in the slot — a body whose own ABI is the
// IMPLEMENTATION's: the tagged `{i8 hasValue, T}` carrier, not the
// interface's. The slot's ABI therefore differed from the call site's, so the
// dispatch passed the NARROW argument where the callee read the carrier: the
// implementation ran with the argument read from the wrong bytes.
//
// MEASURED on the base (r30-c1), the issue's own two-module repro (the
// widened implementation in the exported module, the dispatch in the
// importing one): the importing module printed `e2494160` where `e22` is
// correct — a different value per run under ASan (an undefined read, not a
// stable wrong value). The same-module twin printed `e22`, and so did the
// shape whose implementation is LOCAL to the importing module (#10815's
// fix).
//
// ORACLE: `runAotModules` (a real `-c` library object and an `--import`
// application) for the value rows, `runAotModulesChecked` (generated-code
// ASan + LSan) for the 200-iteration row; exact stdout and exit code.
//
// per §11.2, §12, §12.1, §14.1, §28.9 (issue #10816)

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAotModules;
using bezel::test::runAotModulesChecked;

namespace {

// The EXPORTED module: a generic interface `I<T>`, and a generic class
// `E<U>` implementing `I<int>` whose override WIDENS the parameter
// (`M(x: int?)` where the interface declares `M(x: T)` at `T = int`).
const char* kLib =
    "module L10816; "
    "public interface I<T> "
    "  method M(x: T): string; "
    "end I; "
    "public class E<U>: I<int> "
    "  public constructor() end constructor; "
    "  public override method M(x: int?): string "
    "    if x = null then return \"enull\"; end if; "
    "    return \"e\" + x!.ToString(); "
    "  end M; "
    "end E;";

JitResult runMain(const std::string& mainBody) {
    const std::string mainSrc =
        "module M10816; "
        "import L10816; "
        "public class Program10816 "
        "  public static method Main(): int " + mainBody +
        "    return 0; "
        "  end Main; "
        "end Program10816;";
    return runAotModules({ModuleSource{"L10816", kLib},
                          ModuleSource{"M10816", mainSrc}},
                         "M10816");
}

void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's own shape: the widened implementation lives in the EXPORTED
// module and the dispatch runs in the importing one, through the imported
// interface.
//
// Base (r30-c1): `e2494160` — the implementation read the payload from the
// bytes next to the argument (the caller's value was 22).
BEZEL_TEST(xmod_itable_slot_argument_values_10816,
           imported_widened_implementation_reads_the_callers_value_spec_11_2) {
    expectClean(runMain(
        "    var q: L10816.I<int> := new L10816.E<string>(); "
        "    Console.WriteLine(q.M(22)); "),
        "e22\n");
}

// The same shape with a RECORD argument is NOT a row: the IMPORTED interface's
// member is placeholder-compiled (§14.1 / §2.8.3 rule 4's erasure), so the
// caller's record crosses at the erased `int` width and the call site emits
// malformed IR — the §2896 erasure residual, a different defect from this one.
// MEASURED on the base and with this fix alike; reported to the coordinator as
// new-defect material.

// The LAYOUT-MOVING twin of the row above: the exported class carries a field
// of its own type parameter, so the instantiation's layout differs from the
// erased template's and the importer RE-LOWERS the implementation body under
// its own substitution instead of installing the exported one
// (`buildImportedGenericVtable`'s layout-moving arm). That re-lowered body
// carries the IMPLEMENTATION's ABI too, so the slot needs the same bridge.
//
// Base (r30-c1): `e2483584` — the same wrong-bytes read, through the other
// arm of the same builder.
BEZEL_TEST(xmod_itable_slot_argument_values_10816,
           imported_widened_implementation_of_a_layout_moving_class_reads_the_callers_value_spec_11_2) {
    const std::string lib =
        "module L10816; "
        "public interface I<T> "
        "  method M(x: T): string; "
        "end I; "
        "public class E<U>: I<int> "
        "  public V: U; "
        "  public constructor(v: U) V := v; end constructor; "
        "  public override method M(x: int?): string "
        "    if x = null then return \"enull\"; end if; "
        "    return \"e\" + x!.ToString(); "
        "  end M; "
        "end E;";
    const std::string mainSrc =
        "module M10816; "
        "import L10816; "
        "public class Program10816 "
        "  public static method Main(): int "
        "    var q: L10816.I<int> := new L10816.E<string>(\"z\"); "
        "    Console.WriteLine(q.M(22)); "
        "    return 0; "
        "  end Main; "
        "end Program10816;";
    JitResult r = runAotModules({ModuleSource{"L10816", lib},
                                  ModuleSource{"M10816", mainSrc}},
                                 "M10816");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "e22\n");
}

// 200 iterations under the checked oracle (generated-code ASan + LSan): the
// implementation must see the caller's value on EVERY iteration. The base
// matched none of them (the garbage payload never equals the caller's value,
// and under ASan the garbage differs per run).
BEZEL_TEST(xmod_itable_slot_argument_values_10816,
           imported_widened_implementation_value_survives_200_iterations_spec_11_2_28_9) {
    const std::string mainSrc =
        "module M10816; "
        "import L10816; "
        "public class Program10816 "
        "  public static method Main(): int "
        "    var ok := 0; "
        "    var q: L10816.I<int> := new L10816.E<string>(); "
        "    var i := 0; "
        "    while i < 200 do "
        "      if q.M(i * 5) = \"e\" + (i * 5).ToString() then ok := ok + 1; end if; "
        "      i := i + 1; "
        "    end while; "
        "    Console.WriteLine(ok.ToString()); "
        "    return 0; "
        "  end Main; "
        "end Program10816;";
    JitResult r = runAotModulesChecked({ModuleSource{"L10816", kLib},
                                        ModuleSource{"M10816", mainSrc}},
                                       "M10816");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
}
