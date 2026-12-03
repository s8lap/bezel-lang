// Regression tests for issue #10202 — an `Array<T>` element read stored into
// an `Object`-typed CLASS field, inside a GENERIC method, was taken RAW at
// `T = string`: the field took no reference of its own, the array's element
// slot released the string at the array's disposal, and the field still named
// it — a measured heap-use-after-free.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.9 (v0.361) *Runtime-managed types*: "`string` — pervasive;
//     created by literals, interpolation, concatenation, and library methods"
//     is runtime-managed — "the type's lifetime is managed by the runtime
//     without user involvement" — and "no runtime lifetime mechanism exists
//     for user-defined classes at all", so a `string` and a class instance are
//     NOT the same kind of value.
//   * spec §14.1 (v0.361) *Generic declarations* *Instantiation and its
//     site*: "an instantiation of a generic declaration is the constructed
//     type or constructed member obtained by substituting type arguments for
//     its type parameters" — so the member that RUNS at `T = string` is the
//     `string` instantiation, and §3.6's rule 2 evaluates a derived type
//     property per INSTANTIATION, after the substitution.
//   * spec §8.6 / §28.9 (v0.361): a reference type is not boxed, so a
//     `string` stored into an `Object` slot IS the string's pointer — and a
//     runtime-managed value stored into a slot that outlives the store must
//     hold a reference of its own, or the slot's value dies with its
//     producer's.
//
// THE DEFECT. The OBJECT-STRING STORAGE FIELD store (fix #8214,
// `lowerObjectStringFieldStore`) is gated on the SOURCE's STATIC TYPE being
// `string`. Inside a generic body that type is the FORMAL's own declared type
// (`T`), never `string`, so at `T = string` the store fell through to the
// dynamic-box discipline (`lowerDynBoxFieldStore`), which retains only a BOX
// and leaves a runtime-managed value RAW.
//
// MEASURED on the base (r30-c1, `bezelc --sanitize=address`, 200 iterations):
// `AddressSanitizer: heap-use-after-free` — a READ of size 8 in `main`,
// freed by `bz$strElemRelease` (the array's element release). No stdout.
//
// THE FIX. The store's source test resolves the source's type through the
// ACTIVE monomorphization binding (§14.1 / §3.6 rule 2), so at `T = string`
// the `Object` field takes the same independent +1 the concrete-string store
// takes: a +1 producer's reference is TRANSFERRED, anything else is RETAINED.
//
// THE RESIDUAL LEAK, AND WHY THE ROWS ARE LENIENT. The give-back half is not
// here and cannot be: an `Object` slot may hold a class instance, a box, a
// function value or a string, and no runtime type discriminator says which
// (issue #5059), so no release keyed on the slot is sound. The field's +1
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
// tests/codegen/generic_typeparam_named_set_index_7203_test.cpp and
// tests/codegen/const_local_string_release_3416_test.cpp). It adds no
// `runAotChecked` call site: that token is the denominator of
// `scripts/check_toolchain_skip_surface.py`.
//
// THE CONTROLS. The last row pins the shape this fix must NOT admit: a CLASS
// instance stored through the SAME generic store. A class instance is not
// runtime-managed (§28.9), so §28.11's class/interface BORROW row applies and
// the store keeps its BORROW — the fix must not take a reference of a class
// instance (a spurious retain would corrupt the instance's first field). The
// control's source OUTLIVES the collection, so it is green on the base and on
// the tip, and it goes RED under a plausible wrong fix: one that retains
// every type-parameter-typed source as if it were a string.
//
// THE SECOND ROW is the `??=` TWIN of the store (§6.6 / §7.7): the same
// element read, stored by a coalescing assignment into a NULLABLE field. The
// base had the same use-after-free there, so the row pins the twin of the fix
// and not only the `:=` site.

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

// The issue's own program, VERBATIM from #10202's repro: a GENERIC method
// `Grab<T>(h: OH, l: Array<T>)` that stores the array's last element read
// into an `Object`-typed class field, called at `T = string` over 200
// iterations. The expected stdout is the sum of the 200 lengths of
// "p0" … "p199" (690).
const char* kIssueProgram =
    "module M;\n"
    "public class OH\n"
    "  public O: Object := 0;\n"
    "  public constructor() end constructor;\n"
    "end OH;\n"
    "class Program\n"
    "  public static method Grab<T>(h: OH, l: Array<T>): int\n"
    "    h.O := l[l.Count - 1];\n"
    "    return 0;\n"
    "  end Grab;\n"
    "  public static method Main(): int\n"
    "    var acc := 0;\n"
    "    var hs := new OwningArray<OH>();\n"
    "    for var i in 0..<200 do\n"
    "      var arr := new Array<string>();\n"
    "      arr.Add(\"p\" + i.ToString());\n"
    "      var h := new OH();\n"
    "      acc := acc + Grab<string>(h, arr);\n"
    "      hs.Add(move h);\n"
    "    end for;\n"
    "    for var e in hs do acc := acc + e.O.ToString().Length; end for;\n"
    "    Console.WriteLine(acc);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `??=` TWIN of the same store (§6.6 / §7.7): the field is NULLABLE, so
// the coalescing assignment really fires and really stores the element read.
// The base had the same use-after-free here (the `??=` twin of the #8214 store
// was gated on the source's static type too), so the row pins the twin of the
// fix, not just the `:=` site.
const char* kCoalesceProgram =
    "module M;\n"
    "public class OH\n"
    "  public O: Object?;\n"
    "  public constructor() end constructor;\n"
    "end OH;\n"
    "class Program\n"
    "  public static method Grab<T>(h: OH, l: Array<T>): int\n"
    "    h.O ??= l[l.Count - 1];\n"
    "    return 0;\n"
    "  end Grab;\n"
    "  public static method Main(): int\n"
    "    var acc := 0;\n"
    "    var hs := new OwningArray<OH>();\n"
    "    for var i in 0..<200 do\n"
    "      var arr := new Array<string>();\n"
    "      arr.Add(\"p\" + i.ToString());\n"
    "      var h := new OH();\n"
    "      acc := acc + Grab<string>(h, arr);\n"
    "      hs.Add(move h);\n"
    "    end for;\n"
    "    for var e in hs do acc := acc + e.O!.ToString().Length; end for;\n"
    "    Console.WriteLine(acc);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// BOUNDARY CONTROL: the SAME generic store, with the type argument `Object`
// and a CLASS INSTANCE in the (type-erased) element slot. A class instance is
// NOT runtime-managed (§28.9), so the store keeps its BORROW and takes no
// reference — a fix that retained every type-parameter-typed source would
// decrement the instance's first field (the measured #8344 failure) and make
// this row go red. The instance OUTLIVES the array (it is created once, before
// the loop), so the row is green on the base and on the tip.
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
    "  public static method Grab<T>(h: OH, l: Array<T>): int\n"
    "    h.O := l[l.Count - 1];\n"
    "    return 0;\n"
    "  end Grab;\n"
    "  public static method Main(): int\n"
    "    var acc := 0;\n"
    "    var hs := new OwningArray<OH>();\n"
    "    var keep := new Item(7);\n"
    "    for var i in 0..<200 do\n"
    "      var arr := new Array<Object>();\n"
    "      arr.Add(keep);\n"
    "      var h := new OH();\n"
    "      acc := acc + Grab<Object>(h, arr);\n"
    "      hs.Add(move h);\n"
    "    end for;\n"
    "    for var e in hs do acc := acc + e.O.ToString().Length; end for;\n"
    "    Console.WriteLine(acc);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The issue's own shape: a `T`-typed source (an `Array<T>` element read)
// stored into an `Object`-typed class field inside a generic method, at
// `T = string`. RED without the fix: `AddressSanitizer: heap-use-after-free`
// on the later read (the array's element release freed the string under the
// field). GREEN with it: the program prints 690 and no sanitizer report fires.
BEZEL_TEST(codegen_object_field_store_type_param_string_10202,
           t_object_field_store_of_a_type_param_string_is_not_a_use_after_free) {
    expectNoUseAfterFree(kIssueProgram, "690\n");
}

// The `??=` TWIN of the same store: the same use-after-free on the base, the
// same fix on the tip. The field is nullable, so the coalescing assignment
// fires (on a non-nullable field the language never evaluates the right
// operand, §7.7).
BEZEL_TEST(codegen_object_field_store_type_param_string_10202,
           t_object_field_coalesce_store_of_a_type_param_string_is_not_a_use_after_free) {
    expectNoUseAfterFree(kCoalesceProgram, "690\n");
}

// BOUNDARY CONTROL: the SAME generic store with a CLASS INSTANCE in the slot.
// The store keeps its borrow and takes no reference of the instance (§28.9:
// no runtime lifetime mechanism exists for user-defined classes), so the
// program runs clean on the base and on the tip — and goes RED under a fix
// that retained every type-parameter-typed source as if it were a string.
BEZEL_TEST(codegen_object_field_store_type_param_string_10202,
           t_object_field_store_of_a_class_instance_keeps_its_borrow) {
    // 200 holders, each naming the SAME instance; `Item`'s `ToString` is
    // "M.Item" (six characters), so the sum is 200 * 6 = 1200.
    expectNoUseAfterFree(kClassInstanceProgram, "1200\n");
}
