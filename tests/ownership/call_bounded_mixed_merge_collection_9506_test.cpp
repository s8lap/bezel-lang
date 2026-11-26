// Regression tests for issue #9506 — a CALLER-OWNED closure local passed BY
// VALUE to a user method whose plain (non-`scoped`) function-typed PARAMETER
// is the BORROW arm of a MIXED conditional, where the callee then stores the
// MERGE into a COLLECTION, was accepted by sema — and the caller's closure
// cell was stranded: 64 B per call.
//
// THE DEFECT.
//
// §28.14 (v0.360) makes a function-typed parameter declared WITHOUT `scoped`
// CALL-BOUNDED, and names the sinks it may not reach:
//
//   "It may not be stored in a field of any object (…), **stored into any
//    collection, a local one included** (…), returned, captured by a closure
//    that itself escapes the callee (…), or forwarded into a `scoped`
//    parameter position"
//
// and §28.3.8 (v0.360), *Announcement-erasing positions (the sink rule)*,
// states the same rule for the value a store carries:
//
//   "While its source set is non-empty, a function value may not be stored in
//    a field, in any collection, in a property or indexer, or through an `out`
//    or `ref` parameter …"
//
// The MERGE of a MIXED conditional is such a value. §28.3.4 (v0.360) gives an
// if-expression the MEET of its arms' ownership states; #9257 (v0.359)
// NORMALIZED the mixed merge to +1 — `lowerConditional` RETAINS the borrow arm
// IN ITS OWN BLOCK — so the merge carries one reference of its OWN on every
// path (§28.9, v0.360: "runtime management governs the FUNCTION VALUE ITSELF
// — the heap-allocated closure object that backs it"). The merge is therefore
// an OWNED function value that CARRIES the parameter's reference: the
// caller's closure cell. A function-typed holder (§28.11's element-slot
// policy: a runtime-managed-reference element in a borrowing collection is a
// shared-reference slot) may not receive it — the holder reads the value back
// with the EMPTY source set (§28.3.8's Provenance clause 5), so the callback
// would outlive the call it is bounded by.
//
// MEASURED on the base (r30-c1), the issue's own repro, over 200 iterations
// with `bezelc --sanitize=address`:
//
//   stdout `0` (correct)
//   "SUMMARY: AddressSanitizer: 12800 byte(s) leaked in 200 allocation(s)."
//
// — the CALLER's own +1 on the closure cell, stranded: the callee-body walk
// fails closed on the store of the merge (its alias discipline admits only an
// invocation or a forward to another call-bounded position), so the escape
// walk classifies the caller's argument read as an ESCAPE and never arms the
// caller's scope-end release. The leak is the safe direction (never a
// use-after-free), but it is a leak: 64 B per call.
//
// THE FIX. `MethodOwnership::callBoundedMixedMergeSource` (src/ownership/
// Ownership_Checks.cpp) reads the MIXED merge — exactly one arm carries a
// call-bounded source and the other does not — and the §28.14 scan reports
// the §28.3.8 sink when such a merge reaches a collection store.
//
// THE BOUNDARY. The ALL-OWNED merge (`if c then P else Q`) carries no source
// at all (§28.3.8's Provenance clause 2: "a static method reference carries
// the empty set") and stays admitted. The ALL-BORROW merge (`if c then g else
// g`) is a BORROW of the parameter (§28.3.4's meet: borrowed ⊓ borrowed =
// borrowed), and a borrow's store is §28.11's *borrowing collections* rule —
// "stores the borrow; the element's source must outlive the collection's use
// of it" — which a purely local collection satisfies; whether the DIRECT
// spelling (the parameter itself stored in a collection) must also be
// rejected is #5518's open question, which this lane does not decide.
//
// ORACLE. `runAot` — the program's own verdict is the thing under test: it
// must be REJECTED at compile time with the §28.3.8 sink diagnostic. The
// leak cannot be observed through this oracle (the program does not compile),
// and the leak's disappearance FOLLOWS from the rejection: the shape cannot
// arise, so the codegen's fail-closed escape has nothing to strand.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §28.3.8 sink diagnostic, verbatim (the `reportCallBoundedHolderStore`
// wording, as #9352 / #9353 use it for the choice payload and the collection
// fill argument).
const char* kHolderStore =
    "may not be stored into a collection — a function-typed holder admits "
    "only a capture-free value";

// The program was REJECTED at compile time, with the §28.3.8 sink
// diagnostic. `failedAtCompileTimeWithRealLocation` pins the compile-time
// outcome explicitly (a bare `!r.ran` cannot tell a rejection from a crash).
void expectReject(const JitResult& r) {
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, kHolderStore));
}

// The program was ADMITTED — no diagnostics at all.
void expectAdmitted(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(r.diagnostics.diagnostics().empty());
}

}  // namespace

// ROW 1 — THE ISSUE'S LITERAL REPRO. The callee's formal `g` is the BORROW
// arm of a mixed conditional whose other arm is a method reference (`P`, a +1
// producer); the callee binds the merge to its own local `f` and stores it in
// a local `Array<(int) -> int>`.
//
// RED on the base: the program COMPILES there (and leaks 12800 B over 200
// iterations). GREEN with the fix: it is rejected with the §28.3.8 sink.
BEZEL_TEST(call_bounded_mixed_merge_collection_9506,
           issue_repro_mixed_merge_stored_in_a_local_array_rejected_spec_28_3_8) {
    auto r = runAot(
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Use(g: (int) -> int): int "
        "    var arr: Array<(int) -> int> := []; "
        "    var f := (if true then P else g); "
        "    arr.Add(f); "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use(g); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectReject(r);
}

// ROW 2 — the LIST spelling: the same merge stored in a `LinkedList<(int) ->
// int>`. §28.14: "stored into any collection, a local one included" — the
// collection family is not the question.
//
// RED on the base (accepted, and leaking 51200 B over 200 iterations — the
// linked list's own backing too). GREEN with the fix.
BEZEL_TEST(call_bounded_mixed_merge_collection_9506,
           mixed_merge_stored_in_a_local_linked_list_rejected_spec_28_3_8) {
    auto r = runAot(
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Use(g: (int) -> int): int "
        "    var l: LinkedList<(int) -> int> := []; "
        "    var f := (if true then P else g); "
        "    l.Add(f); "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use(g); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectReject(r);
}

// ROW 3 — the DICTIONARY spelling: the merge stored in the VALUE slot of a
// local `Dictionary<int, (int) -> int>`.
//
// RED on the base (accepted, and leaking 25600 B over 200 iterations).
// GREEN with the fix.
BEZEL_TEST(call_bounded_mixed_merge_collection_9506,
           mixed_merge_stored_in_a_local_dictionary_value_slot_rejected_spec_28_3_8) {
    auto r = runAot(
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Use(g: (int) -> int): int "
        "    var d: Dictionary<int, (int) -> int> := []; "
        "    var f := (if true then P else g); "
        "    d.Add(1, f); "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use(g); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectReject(r);
}

// ROW 4 — the `case`-EXPRESSION spelling: §28.3.4's if-expression row names
// "the result of an expression-position `case`" as the same meet, so the
// merge is the same owned value and the same sink.
//
// RED on the base (accepted, and leaking 25600 B over 200 iterations).
// GREEN with the fix.
BEZEL_TEST(call_bounded_mixed_merge_collection_9506,
           mixed_merge_case_expression_stored_in_a_local_array_rejected_spec_28_3_8) {
    auto r = runAot(
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Use(g: (int) -> int): int "
        "    var arr: Array<(int) -> int> := []; "
        "    var f := (case true of true => P, _ => g); "
        "    arr.Add(f); "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use(g); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectReject(r);
}

// ROW 5 — CONTROL (must stay admitted, on the base AND on the tip): the
// ALL-OWNED merge. Both arms are producers (`P`, `Q`), so the merge's source
// set is EMPTY (§28.3.8's Provenance clause 2: "a static method reference
// carries the empty set") and §28.3.8's sink rule does not reach it. It is
// the same shape with a legal value.
//
// GREEN on the base and on the tip. RED under the plausible wrong fix that
// rejects EVERY merge (the fix that reads the conditional and rejects it
// without asking which arm carries the source).
BEZEL_TEST(call_bounded_mixed_merge_collection_9506,
           all_owned_merge_stored_in_a_local_array_stays_admitted_spec_28_3_8) {
    auto r = runAot(
        "module M; "
        "public class Program "
        "  static method P(i: int): int => i; "
        "  static method Q(i: int): int => i + 1; "
        "  static method Use(g: (int) -> int): int "
        "    var arr: Array<(int) -> int> := []; "
        "    var f := (if true then P else Q); "
        "    arr.Add(f); "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "      t := t + Program.Use(g); "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectAdmitted(r);
}

// ROW 6 — CONTROL (must stay admitted, on the base AND on the tip): the
// ALL-BORROW merge. Both arms are the parameter, so the merge is a BORROW of
// it (§28.3.4's meet: borrowed ⊓ borrowed = borrowed) and its store is
// §28.11's *borrowing collections* rule — "stores the borrow; the element's
// source must outlive the collection's use of it" — which a purely local
// collection satisfies. (The DIRECT spelling — the parameter itself stored in
// a collection — is #5518's open question, which this lane does not decide.)
//
// This row pins the SEMANTIC verdict only: the program is admitted on the
// base AND on the tip. MEASURED: the program LEAKS on the base too (12800 B
// over 200 iterations) — the same root cause as the direct spelling (the
// local-collection exemption in the §28.14 sink check), filed as a separate
// defect; it is not this lane's shape to decide.
//
// GREEN on the base and on the tip. RED under the plausible wrong fix that
// rejects every merge that carries the parameter (the fix that reads the
// conditional and treats every carrier as the mixed merge).
BEZEL_TEST(call_bounded_mixed_merge_collection_9506,
           all_borrow_merge_stored_in_a_local_array_stays_admitted_spec_28_3_8) {
    auto r = runAot(
        "module M; "
        "public class Program "
        "  static method Use(g: (int) -> int): int "
        "    var arr: Array<(int) -> int> := []; "
        "    var f := (if true then g else g); "
        "    arr.Add(f); "
        "    return 0; "
        "  end Use; "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0 ..< 200 do "
        "      var g := lambda(x: int) => x * 7; "
        "    end for; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectAdmitted(r);
}
