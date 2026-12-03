// Regression tests for issue #10185 — a `string` parameter stored into an
// `Array<Object>` element slot was taken RAW: the slot kept no reference of
// its own, while the SOURCE's own reference was released at its scope end
// (a `string` local's release is armed — the #1430 relaxation), so the later
// read of the element was a heap-use-after-free.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.9 (v0.361) *Runtime-managed types*: "`string` is pervasive …
//     the type's lifetime is managed by the runtime without user involvement";
//     §3.6's derived-type properties add that a runtime-managed reference "has
//     unbounded lifetime by construction" — so it carries no borrow
//     obligation, and a SLOT that holds one must hold a reference of its own.
//   * spec §28.11 (v0.361) *The element slot policy*: the table classifies a
//     slot by the collection's family and the ELEMENT TYPE's category; its
//     note classifies an `Object` element type by the class/interface row (a
//     BORROW slot: the collection disposes nothing through it). The VALUE the
//     slot holds may still be a runtime-managed reference, and then the
//     uniform +1 applies: the store "stores the reference".
//   * spec §28.11 (v0.361) *Value-copy members*: "a copy whose elements carry
//     no borrow — a value type that carries none, a null-source value, a
//     `string`, a sendable element — is a copy and nothing more" — a `string`
//     element carries no borrow, so nothing in the borrow-lifetime rules
//     (§28.3) constrains where it may be stored; the slot's own reference is
//     what keeps it alive.
//
// THE DEFECT. The `Add` / `Push` / `Enqueue` / `Insert` element store of a
// built-in collection (src/codegen/LlvmBackend_Calls.cpp) retains a `string`
// only when the ELEMENT TYPE is `string` (the `arrIsStringElem` row of
// §28.11's *runtime-managed reference* row). For a T-ERASED element slot
// (`Array<Object>`) the source's static type AT THE STORE is `Object`, not
// `string`, so that retain never fired and the slot aliased the source's
// pointer. MEASURED on the base (r30-c1, `bezelc --sanitize=address`, 200
// iterations): `AddressSanitizer: heap-use-after-free` on the final read.
//
// THE FIX. The store TAKES a reference of the slot's own when the slot is
// T-ERASED (`Object` / interface) and the SOURCE's STATIC TYPE is a
// runtime-managed reference (`string`) — a fresh +1 producer's reference is
// TRANSFERRED, anything else is RETAINED, exactly the rule the `string`-
// element row already applies.
//
// THE RESIDUAL LEAK, AND WHY THE ROWS ARE LENIENT. The give-back half is not
// here: an `Object` element slot's collection gives no reference back,
// because there is no runtime type discriminator behind an `Object` erasure
// (issue #5059: `bz_obj_is_string` is a NEGATION heuristic that also answers
// "string" for the vtable-less builtin collections, so it cannot decide a
// RELEASE). The reference the store takes is therefore the conservative leak
// direction the GENERIC twin of this shape already has (issue #8648 tracks
// the same slot's leak) — measured, the tip's non-generic twin has EXACTLY
// the generic twin's profile (7074 B / 388 allocations over 200 iterations)
// where the base had a use-after-free. A leak is the safe direction; a
// use-after-free is not. The rows below therefore use the lenient checked
// oracle (generated-code AddressSanitizer ON, LeakSanitizer OFF): a
// use-after-free aborts the program (so the exit code and the stdout both
// change) and is a hard failure; the leak is tolerated and NOT pinned.
//
// The two boundary controls are the shapes that must stay leak-or-clean and
// never become a use-after-free:
//   * a CLASS instance stored into the same `Array<Object>` slot — a class
//     instance is NOT runtime-managed (§28.9: it is freed by compiler-
//     inserted code at a statically-known point, never by a reference count),
//     so §28.11's borrow row applies and the store keeps its BORROW. The fix
//     must not take a reference of a class instance; the control's source
//     outlives the collection, so it is green on the base and on the tip.
//   * a FRESH +1 producer stored into the same slot — the transfer arm of
//     the rule. The producer's own reference becomes the slot's, so the
//     producer must not be released as well; a fix that released it would be
//     a use-after-free under the slot. Green on the base and on the tip.
//
// The class-instance shape whose source does NOT outlive the collection (the
// caller's local instance disposed at its scope end) is a DIFFERENT defect —
// §28.11's borrow row with §28.3's borrow-lifetime rules, which sema does
// not enforce for this call shape. It is filed separately (see the handback)
// and is NOT what this fix claims.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAotChecked;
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

// The strict checked oracle (LeakSanitizer ON): the program must run to
// completion, print `expected`, and report no sanitizer finding. Used for the
// control that is measured leak-free.
void expectNoLeak(const std::string& program, const std::string& expected) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The issue's own caller: a named `string` local `p` built per iteration and
// passed to a callee that stores it into an `Array<Object>`; the expected
// stdout is the sum of the 200 lengths of "p0" … "p199" (690).
//
// `store` is the store the callee performs on the element slot.
std::string objectSlotCallerProgram(const std::string& elemType,
                                     const std::string& store) {
    // The element is read back with `e!` (the force-unwrap) because the
    // NULLABLE element type's read is a member access on a nullable value
    // (§7.4: "member access `.ToString` on a nullable value requires
    // narrowing it to non-null first") — the `!` is a no-op on the
    // non-nullable element types.
    return
        "module M;\n"
        "class Program\n"
        "  public static method Put(x: string, l: Array<" + elemType +
        ">): int\n"
        "    " + store + "\n"
        "    return 0;\n"
        "  end Put;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var arr := new Array<" + elemType + ">();\n"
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

}  // namespace

// The issue's own shape: a `string` PARAMETER stored into an `Array<Object>`
// element slot. RED without the fix: `AddressSanitizer: heap-use-after-free`
// on the final read (the source's own release freed the string under the
// slot). GREEN with it: the program prints 690 and no sanitizer report fires.
BEZEL_TEST(codegen_object_element_store_string_formal_10185,
           t_object_element_store_of_a_string_formal_is_not_a_use_after_free) {
    expectNoUseAfterFree(objectSlotCallerProgram("Object", "l.Add(x);"),
                         "690\n");
}

// The `Insert` twin of the same store — the same omission in the same file
// (a different arm of the same element-store lowering). RED without the fix
// with the identical heap-use-after-free signature.
BEZEL_TEST(codegen_object_element_store_string_formal_10185,
           t_object_element_insert_of_a_string_formal_is_not_a_use_after_free) {
    expectNoUseAfterFree(objectSlotCallerProgram("Object", "l.Insert(0, x);"),
                         "690\n");
}

// The NULLABLE element slot (`Array<Object?>`) — §3.6's *Nullable forms* rule
// reads the element category of `V?` as `V`, nullability stripped, so the
// slot is the same `Object` slot and the store is the same store. RED without
// the fix with the identical heap-use-after-free signature.
BEZEL_TEST(codegen_object_element_store_string_formal_10185,
           t_nullable_object_element_store_of_a_string_formal_is_not_a_use_after_free) {
    expectNoUseAfterFree(objectSlotCallerProgram("Object?", "l.Add(x);"),
                         "690\n");
}

// BOUNDARY CONTROL 1: a CLASS instance stored into the SAME `Array<Object>`
// element slot. A class instance is not runtime-managed (§28.9), so §28.11's
// borrow row applies: the store keeps its BORROW and takes no reference. The
// source here outlives the collection, so the row is green on the base and on
// the tip — and it turns RED under the plausible wrong fix "take a reference
// of every `Object`-slot source", which would run the class instance's
// pointer through the string retain.
BEZEL_TEST(codegen_object_element_store_string_formal_10185,
           t_class_instance_element_store_keeps_its_borrow) {
    expectNoLeak(
        "module M;\n"
        "class Box\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "end Box;\n"
        "class Program\n"
        "  public static method Put(x: Box, l: Array<Object>): int\n"
        "    l.Add(x);\n"
        "    return 0;\n"
        "  end Put;\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var arr := new Array<Object>();\n"
        "    var b := new Box(7);\n"
        "    for var i in 0..<200 do\n"
        "      acc := acc + Put(b, arr);\n"
        "    end for;\n"
        "    for var e in arr do acc := acc + e!.ToString().Length; end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "1000\n");
}

// BOUNDARY CONTROL 2: a FRESH +1 producer stored into the SAME `Array<Object>`
// element slot — the transfer arm of the rule. The producer's single
// reference becomes the slot's, so the producer must NOT be released as well;
// a fix that released it would be a use-after-free under the slot. Green on
// the base and on the tip.
BEZEL_TEST(codegen_object_element_store_string_formal_10185,
           t_fresh_producer_element_store_is_not_a_use_after_free) {
    expectNoUseAfterFree(
        "module M;\n"
        "class H\n"
        "  public V: int;\n"
        "  public constructor(v: int) V := v; end constructor;\n"
        "  public method Mint(): string return \"KM\" + V.ToString(); end Mint;\n"
        "end H;\n"
        "class Program\n"
        "  public static method Main(): int\n"
        "    var acc := 0;\n"
        "    var arr := new Array<Object>();\n"
        "    var h := new H(7);\n"
        "    for var i in 0..<200 do\n"
        "      arr.Add(h.Mint());\n"
        "      acc := acc + 1;\n"
        "    end for;\n"
        "    for var e in arr do acc := acc + e!.ToString().Length; end for;\n"
        "    Console.WriteLine(acc);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n",
        "800\n");
}
