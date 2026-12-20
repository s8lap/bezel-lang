// Regression tests for issue #10653 — an `Object`-typed LOCAL that aliases a
// `string` inside a GENERIC method took NO reference of its own, so the
// CALLER's release of the argument freed the string under the `Object`-typed
// field the alias was stored into — a measured heap-use-after-free.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.9 (v0.363) *Runtime-managed types*: "`string` — pervasive;
//     created by literals, interpolation, concatenation, and library methods"
//     is runtime-managed — "the type's lifetime is managed by the runtime
//     without user involvement" — so a value stored into a slot that outlives
//     the store must hold a reference of its own.
//   * spec §14.1 (v0.363) *Generic declarations* *Instantiation and its
//     site*: "an instantiation of a generic declaration is the constructed
//     type or constructed member obtained by substituting type arguments for
//     its type parameters" — and §3.6's rule 2 evaluates a derived type
//     property per INSTANTIATION, after the substitution — so at `T = string`
//     the member that RUNS is the `string` instantiation and the formal IS a
//     `string`.
//   * spec §8.6 (v0.363): a reference type is not boxed, so a `string` stored
//     into an `Object` slot IS the string's pointer.
//
// THE DEFECT. The `Object`-typed local that aliases a `string` takes its own
// `+1` at bind (fix #2900: `Emitter::collectObjectStringReleaseEligible` →
// `objectStringBorrowAll_` → the bind-site `emitStringRetain` in
// `lowerLocalDecl`), and its scope-end release is armed only when the alias
// never escapes — so an alias that escapes into a field KEEPS its reference
// (a bounded leak, never a dangling read). Two things kept that discipline
// from reaching a GENERIC body:
//
//   * the SPECIALIZED body never ran that walk at all (fix #10653: the
//     specialization prolog in `Emitter::buildSpecializedMethodFn` now runs
//     `collectObjectStringReleaseEligible` and pins
//     `objectStringReleaseEligibleFn_`, mirroring `emitFunctionBody`); and
//   * the walk's source test admitted only a source whose STATIC type is the
//     `string` primitive, and inside a generic body the source's static type
//     is the FORMAL's own declared type (`T`) — the same "type parameter
//     bound to `string`" twin that fix #10202 (the field store) and fix
//     #10212 (the `as Object` store) added on the STORE side.
//
// The FREE is the CALLER's: the argument is an unbound `+1` producer (the
// interpolated temporary), so the caller's #429 ARGUMENT-PASS release drops
// it at the call's post-call point; the field still named the string.
//
// MEASURED on the base (r30-c1 @ 6714958fc, `bezelc --sanitize=address`, 200
// iterations): `AddressSanitizer: heap-use-after-free` — a READ of size 8 in
// `main`, no stdout.
//
// THE RESIDUAL LEAK, AND WHY THE ROWS ARE LENIENT. The give-back half is not
// here and cannot be: an `Object` slot may hold a class instance, a box, a
// function value or a string, and no runtime type discriminator says which
// (issue #5059), so no release keyed on the slot is sound. The alias's `+1`
// therefore LEAKS — measured, the tip's generic twin has EXACTLY the
// non-generic twin's profile (7290 B / 400 allocations over 200 iterations)
// where the base had a use-after-free. A leak is the safe direction; a
// use-after-free is not. The rows below therefore run with LeakSanitizer OFF
// (the harness's `detect_leaks=0` leg) and the AddressSanitizer ON: a
// use-after-free PRINTS A REPORT, which the harness turns into a failed row
// (`ran` false, `exitCode` -1, the report in the diagnostics) — so the row is
// RED on the base — while the leak is tolerated and NOT pinned.
//
// THE HARNESS. The two-argument `runAot` overload with
// `opts.sanitizeAddress = true` — the house precedent for a row that must see
// a generated-code memory error (see
// tests/codegen/object_field_store_type_param_string_10202_test.cpp and
// tests/codegen/const_local_string_release_3416_test.cpp). It adds no
// `runAotChecked` call site: that token is the denominator of
// `scripts/check_toolchain_skip_surface.py`.
//
// THE CONTROL. The last row pins the shape this fix must NOT admit: a CLASS
// INSTANCE aliased through the SAME generic store. A class instance is not
// runtime-managed (§28.9), so the alias keeps its BORROW — the fix must not
// take a reference of a class instance (a spurious retain would corrupt the
// instance's first field). The instance OUTLIVES the loop, so the control is
// green on the base and on the tip, and it goes RED under a plausible wrong
// fix: one that retains every type-parameter-typed source as if it were a
// string.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    return text;
}

// Run `program` with the GENERATED code AddressSanitizer-instrumented (the
// harness's `detect_leaks=0` leg: the residual leak of the `Object` slot is
// tolerated and NOT pinned — see the file header) and assert the program's
// stdout. A use-after-free PRINTS A REPORT, which the harness turns into a
// failed row: `ran` stays false, `exitCode` is -1, and the report is in the
// diagnostics. So every assertion here is RED on the base.
void expectNoUseAfterFree(const std::string& program,
                          const std::string& expected) {
    bezel::codegen::CodegenOptions opts;
    opts.sanitizeAddress = true;
    opts.checkedContracts = true;
    JitResult r = runAot(program, opts);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("AddressSanitizer") ==
                      std::string::npos);
}

// The issue's own program, VERBATIM from #10653's repro: a GENERIC method
// `Put<T>(x: T, h: OH)` that binds the formal to an `Object`-typed local and
// stores that local into an `Object`-typed class field, called at
// `T = string` over 200 iterations. The expected stdout is the sum of the 200
// lengths of "p0" … "p199" (690).
const char* kIssueProgram =
    "module M;\n"
    "public class OH\n"
    "  public O: Object := 0;\n"
    "  public constructor() end constructor;\n"
    "end OH;\n"
    "class Program\n"
    "  public static method Put<T>(x: T, h: OH): int\n"
    "    var o: Object := x;\n"
    "    h.O := o;\n"
    "    return 0;\n"
    "  end Put;\n"
    "  public static method Main(): int\n"
    "    var acc := 0;\n"
    "    var hs := new OwningArray<OH>();\n"
    "    for var i in 0..<200 do\n"
    "      var h := new OH();\n"
    "      acc := acc + Put<string>($\"p{i}\", h);\n"
    "      hs.Add(move h);\n"
    "    end for;\n"
    "    for var e in hs do acc := acc + e.O.ToString().Length; end for;\n"
    "    Console.WriteLine(acc);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// BOUNDARY CONTROL: the SAME generic alias with a CLASS INSTANCE as the
// source. A class instance is NOT runtime-managed (§28.9), so the alias keeps
// its borrow and takes no reference — a fix that retained every
// type-parameter-typed source would decrement the instance's first field (the
// measured #8344 failure) and make this row go red. The instance OUTLIVES the
// loop (it is created once, before it), so the row is green on the base and
// on the tip.
const char* kClassInstanceProgram =
    "module M;\n"
    "public class Item\n"
    "  public V: int;\n"
    "  public constructor(v: int) V := v; end constructor;\n"
    "end Item;\n"
    "public class OH\n"
    "  public O: Object := 0;\n"
    "  public constructor() end constructor;\n"
    "end OH;\n"
    "class Program\n"
    "  public static method Put<T>(x: T, h: OH): int\n"
    "    var o: Object := x;\n"
    "    h.O := o;\n"
    "    return 0;\n"
    "  end Put;\n"
    "  public static method Main(): int\n"
    "    var acc := 0;\n"
    "    var hs := new OwningArray<OH>();\n"
    "    var keep := new Item(7);\n"
    "    for var i in 0..<200 do\n"
    "      var h := new OH();\n"
    "      acc := acc + Put<Object>(keep, h);\n"
    "      hs.Add(move h);\n"
    "    end for;\n"
    "    for var e in hs do acc := acc + e.O.ToString().Length; end for;\n"
    "    Console.WriteLine(acc);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The issue's own shape: a `T`-typed formal bound to `string`, aliased into
// an `Object`-typed local and stored into an `Object`-typed class field,
// inside a generic method, at `T = string`. RED without the fix:
// `AddressSanitizer: heap-use-after-free` on the later read (the caller's
// release freed the string under the field). GREEN with it: the program
// prints 690 and no sanitizer report fires.
BEZEL_TEST(codegen_object_string_alias_type_param_local_10653,
           t_object_local_alias_of_a_type_param_string_is_not_a_use_after_free) {
    expectNoUseAfterFree(kIssueProgram, "690\n");
}

// BOUNDARY CONTROL: the SAME generic alias with a CLASS INSTANCE in the slot.
// The alias keeps its borrow and takes no reference of the instance (§28.9:
// no runtime lifetime mechanism exists for user-defined classes), so the
// program runs clean on the base and on the tip — and goes RED under a fix
// that retained every type-parameter-typed source as if it were a string.
BEZEL_TEST(codegen_object_string_alias_type_param_local_10653,
           t_object_local_alias_of_a_class_instance_keeps_its_borrow) {
    // 200 holders, each naming the SAME instance; `Item`'s `ToString` is
    // "M.Item" (six characters), so the sum is 200 * 6 = 1200.
    expectNoUseAfterFree(kClassInstanceProgram, "1200\n");
}
