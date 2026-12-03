// Regression tests for issue #10220 — a `string` stored into an `Array<Object>`
// element slot was still taken RAW after #10185, through two SIBLING SPELLINGS
// of the store: the `as Object` cast of the source (`l.Add(x as Object)`) and
// the INDEXER-SET store (`l[0] := x`). The slot kept no reference of its own,
// while the SOURCE's own reference was released at its scope end (a `string`
// local's release is armed — the #1430 relaxation), so the later read of the
// element was a heap-use-after-free.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.9 (v0.361) *Runtime-managed types*: "`string` is pervasive …
//     the type's lifetime is managed by the runtime without user involvement";
//     §3.6's derived-type properties add that a runtime-managed reference "has
//     unbounded lifetime by construction" — so it carries no borrow obligation,
//     and a SLOT that holds one must hold a reference of its own.
//   * spec §28.11 (v0.361) *The element slot policy*: the table classifies a
//     slot by the collection's family and the ELEMENT TYPE's category; its
//     note classifies an `Object` element type by the class/interface row (a
//     BORROW slot: the collection disposes nothing through it). The VALUE the
//     slot holds may still be a runtime-managed reference, and then the
//     uniform +1 applies: the store "stores the reference".
//   * spec §28.3 (v0.361): a `string` contributes NO borrow source, so no
//     borrow-lifetime rule constrains where such a value may sit — the slot
//     must keep it alive itself.
//   * spec §17.4 (v0.361): an `as` conversion produces "a borrow with the same
//     source as `x`" — so the VALUE an `x as Object` carries IS `x`'s string,
//     even though the CONVERSION's static type is `Object`.
//
// THE DEFECT (measured on the base r30-c1, `bezelc --sanitize=address`, 200
// iterations — `AddressSanitizer: heap-use-after-free` on the final read, no
// stdout). #10185's fix (staging 116f44186) retains only when the Add /
// Insert argument's STATIC TYPE is `string`:
//   1. `l.Add(x as Object)` — the static type AT THE STORE is `Object` after
//      the cast, so the rule never fired and the slot took the string RAW.
//      #8214 already looks THROUGH `x as Object` for the FIELD store; this
//      fix reuses that predicate.
//   2. the indexer-set store `l[0] := x` into an `Array<Object>` slot — the
//      `string`-element row of §28.11's table is keyed on the DECLARED
//      ELEMENT TYPE (`arrPol.cat == RuntimeManaged`), which an `Object`
//      element type is not, so the indexer-set took the value RAW.
//
// THE FIX. The store TAKES a reference of the slot's own when the slot is
// T-ERASED (`Object` / interface) and the SOURCE'S STATIC TYPE is a
// runtime-managed reference (`string`) — a fresh +1 producer's reference is
// TRANSFERRED, anything else is RETAINED, exactly the rule the `string`-
// element row already applies. The source's static type is read through
// #8214's own `objectStringSourceIsString` predicate (which sees through an
// `as Object` cast of a `string`), so the `as` spelling is admitted; the
// indexer-set store gets the same rule.
//
// THE RESIDUAL LEAK, AND WHY THE ROWS ARE LENIENT. The give-back half is not
// here: an `Object` element slot's collection gives no reference back,
// because there is no runtime type discriminator behind an `Object` erasure
// (issue #5059: `bz_obj_is_string` is a NEGATION heuristic that also answers
// "string" for the vtable-less builtin collections, so it cannot decide a
// RELEASE). The reference the store takes is therefore the conservative leak
// direction #10185 already records for the `Add` twin (and #8648 tracks the
// same slot's leak). A leak is the safe direction; a use-after-free is not.
// The rows below therefore use the lenient checked oracle (generated-code
// AddressSanitizer ON, LeakSanitizer OFF): a use-after-free aborts the program
// (so the exit code and the stdout both change) and is a hard failure; the
// leak is tolerated and NOT pinned.
//
// NOT IN SCOPE. A CLASS instance stored into the same slot whose source does
// not outlive the collection is a DIFFERENT defect (§28.11's class/interface
// BORROW row with §28.3's borrow-lifetime rules, which sema does not enforce
// for this call shape) — issue #10203. This fix does not claim it, and no
// row here exercises it.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotCheckedLenient;

namespace {

std::string diagnosticText(const bezel::test::JitResult& r) {
    std::string text;
    for (const auto& d : r.diagnostics.diagnostics()) text += d.message + "\n";
    return text;
}

// The strictest oracle this shape can carry: the program is compiled with
// generated-code AddressSanitizer and run with LeakSanitizer OFF (the
// residual leak of §28.11's `Object` slot is tolerated and NOT pinned — see
// the file header). A use-after-free aborts the program, so the exit code
// and the stdout both change and the row fails.
void expectNoUseAfterFree(const std::string& program,
                          const std::string& expected) {
    auto r = runAotCheckedLenient(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
}

// SPELLING 1 — the `as Object` cast of the source. The issue's own shape:
// a `string` PARAMETER cast to `Object` and stored into an `Array<Object>`
// element slot. The expected stdout is the sum of the 200 lengths of
// "p0" … "p199" (690).
std::string asObjectAddProgram() {
    return
        "module M;\n"
        "class Program\n"
        "  public static method Put(x: string, l: Array<Object>): int\n"
        "    l.Add(x as Object);\n"
        "    return 0;\n"
        "  end Put;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var arr := new Array<Object>();\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      acc := acc + Put(p, arr);\n"
        "    end for;\n"
        "    for var e in arr do acc := acc + e!.ToString().Length; end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// SPELLING 2 — the INDEXER-SET store into an `Array<Object>` slot. The
// collection is seeded so every index the store names exists, and each of
// the 200 stores writes its own slot, so all 200 stored strings are read
// back: the expected stdout is again the sum of the 200 lengths of
// "p0" … "p199" (690).
std::string indexerSetProgram() {
    return
        "module M;\n"
        "class Program\n"
        "  public static method Put(x: string, l: Array<Object>, k: int): int\n"
        "    l[k] := x;\n"
        "    return 0;\n"
        "  end Put;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var arr := new Array<Object>();\n"
        "    for var i in 0..<200 do\n"
        "      arr.Add(\"seed\");\n"
        "    end for;\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      acc := acc + Put(p, arr, i);\n"
        "    end for;\n"
        "    for var e in arr do acc := acc + e!.ToString().Length; end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// SPELLING 1: `l.Add(x as Object)` — the `as Object` cast of a `string`
// source into an `Array<Object>` element slot. RED without the fix:
// `AddressSanitizer: heap-use-after-free` on the final read (the source's
// own release freed the string under the slot). GREEN with it: the program
// prints 690 and no sanitizer report fires.
BEZEL_TEST(codegen_object_slot_array_element_string_source_10220,
           t_object_slot_add_as_object_of_a_string_is_not_a_use_after_free) {
    expectNoUseAfterFree(asObjectAddProgram(), "690\n");
}

// SPELLING 2: the indexer-set store `l[k] := x` into an `Array<Object>`
// slot — the same omission in a different store site (the indexer-set, not
// the element-insert). RED without the fix with the identical
// heap-use-after-free signature.
BEZEL_TEST(codegen_object_slot_array_element_string_source_10220,
           t_object_slot_indexer_set_of_a_string_is_not_a_use_after_free) {
    expectNoUseAfterFree(indexerSetProgram(), "690\n");
}

// The `Insert` twin of SPELLING 1 — the same omission in the same file (a
// different arm of the same element-store lowering). RED without the fix
// with the identical heap-use-after-free signature.
BEZEL_TEST(codegen_object_slot_array_element_string_source_10220,
           t_object_slot_insert_as_object_of_a_string_is_not_a_use_after_free) {
    expectNoUseAfterFree(
        "module M;\n"
        "class Program\n"
        "  public static method Put(x: string, l: Array<Object>): int\n"
        "    l.Insert(0, x as Object);\n"
        "    return 0;\n"
        "  end Put;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var arr := new Array<Object>();\n"
        "    for var i in 0..<200 do\n"
        "      var p := \"p\" + i.ToString();\n"
        "      acc := acc + Put(p, arr);\n"
        "    end for;\n"
        "    for var e in arr do acc := acc + e!.ToString().Length; end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "690\n");
}
