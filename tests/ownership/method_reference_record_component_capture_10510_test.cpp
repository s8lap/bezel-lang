// Spec-derived regression test for issue #10510 — a BOUND METHOD REFERENCE
// over a local, stored in a record's function-typed component, was ADMITTED
// while the LAMBDA spelling of the same function value was correctly
// rejected; the record escaped and the call read freed memory.
//
// §27.6 (v0.361) — method references:
//   "the instance is captured at formation — by reference for class- or
//    interface-typed receivers, by copy for value-shaped receivers".
//
// §28.3.8 (v0.361) — *Provenance* clause 2:
//   "A **method reference** contributes its bound receiver's source, as a
//    capture — a receiver of a value type that holds borrows, which formation
//    captures by copy (§27.6), the sources of the borrows it carries, as
//    clause 1 counts a captured local of that type; a static method reference
//    carries the empty set."
//
// §28.3.8 (v0.361), after the *Provenance* clauses:
//   "A **method reference** (§27.6) that binds an instance receiver is the
//    same rule by provenance clause 2: `obj.Method` is a function value whose
//    source set is `obj`'s … and is subject to the closure-escape rules above
//    as if `obj` had been captured by an explicit lambda."
//
// §9.7 (v0.361) — records:
//   "A component whose declared type is a function type admits only a
//    capture-free function value, at construction and in `with`."
//
// §28.3.8 (v0.361) — *Announcement-erasing positions (the sink rule)*:
//   "While its source set is non-empty, a function value may not be stored in
//    a field, in any collection, in a property or indexer, or through an
//    `out` or `ref` parameter, may not be returned from the enclosing method
//    …, and may not reach a set-erasing position."
//
// THE DEFECT (MEASURED on r30-c1 5ab619548, the base of this unit). Over
//
//   record Plain(n: int, f: () -> int);
//   class D { public v: int; public constructor(x: int) v := x; end constructor;
//              public method Val(): int => v; end method; }
//   class H { public static method Mk(): Plain
//                var d := new D(40);
//                return new Plain(2, d.Val);      // ← the METHOD-REFERENCE spelling
//              end Mk; }
//
// the program compiled CLEAN and the record escaped with the reference
// reading the disposed `d` (a heap-use-after-free). The LAMBDA spelling of
// the same function value — `new Plain(2, lambda() => d.Val())` — was
// rejected on the same base with
//
//   "a capture-bearing function value may not be stored in the record
//    component `f` — it captures `d`, an owned scope-bound local whose source
//    is disposed at the end of its scope"
//
// and (in the DIRECT-return shape) with
//
//   "returned closure captures `d` whose source is disposed at scope end"
//
// The spelling was the only difference: §27.6 captures the instance at
// formation and §28.3.8 reads the method reference's set off that receiver,
// so the two are the SAME function value.
//
// THE FIX makes the method-reference spelling read its receiver as the
// capture §28.3.8's clause 2 names, at EVERY sink the lambda spelling is
// rejected at — the record component at construction, the `with` override,
// the holder a local binding is stored into, the field store, the
// `return`, and the escaping receiver capture.
//
// The base-green controls (a method reference that never leaves its method,
// a STATIC method reference) travel to the conformance corpus with the spec
// sentence that decides them — see the producer's corpus-candidates/.
//
// per §27.6, §28.3.8, §9.7, v0.361

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The §9.7 / §28.3.8 diagnostic for a capture-bearing function value stored
// in a record's function-typed component.
const char* kFnComponentStore =
    "a capture-bearing function value may not be stored in the record "
    "component `f`";

// The §28.3 closure-capture escape diagnostic (the direct-return shape).
const char* kReturnedCapture =
    "returned closure captures `d` whose source is disposed at scope end";

// The §28.3.8 sink-rule citation the store diagnostic carries.
const char* kRuleCite = "§9.7 / §28.3.8";

bool diagContains(const JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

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

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The class the method reference is taken over. `Val` reads the field, so
// the reference over a disposed instance reads freed memory.
const char* kCellClass =
    "class Cell\n"
    "  public static n: int := 0;\n"
    "  public v: int;\n"
    "  public constructor(x: int) this.v := x; Cell.n := Cell.n + 1; end constructor;\n"
    "  destructor Cell.n := Cell.n - 1; end destructor;\n"
    "  public method Val(): int => v;\n"
    "end Cell;\n";

}  // namespace

// ===========================================================================
// REJECT — the record component at CONSTRUCTION, the §9.7 store rule.
//
// The issue's own shape, with the record returned through a local (the
// DIRECT-return twin is the row below). MEASURED on the base: the program
// compiled CLEAN (rc 0) and the record escaped with the reference over the
// disposed `d`.
//
// The lambda spelling of the same function value is rejected on the base
// with the SAME diagnostic — the row pins that the method reference now
// takes that path.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           record_component_store_of_method_reference_over_owned_local_rejected_9_7) {
    std::string src =
        "module P; "
        "class Cell "
        "  public static n: int := 0; "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; Cell.n := Cell.n + 1; end constructor; "
        "  destructor Cell.n := Cell.n - 1; end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "record R(f: () -> int); "
        "class H "
        "  public method M(): R "
        "    var d := new Cell(5); "
        "    var r := new R(d.Val); "
        "    return r; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var r := h.M(); "
        "    Console.WriteLine(r.f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kFnComponentStore));
    BEZEL_EXPECT_TRUE(diagContains(r, "it captures `d`"));
    BEZEL_EXPECT_TRUE(diagContains(r, kRuleCite));
}

// ===========================================================================
// REJECT — the DIRECT-return twin: the §28.3 closure-capture escape.
//
// §28.3.8's sink rule reaches the RETURN: "… may not be returned from the
// enclosing method". The lambda spelling is rejected on the base with
// "returned closure captures `d` whose source is disposed at scope end"; the
// method reference must take the same path (and the same diagnostic).
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           direct_return_of_record_over_method_reference_rejected_28_3) {
    std::string src =
        "module P; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "record R(f: () -> int); "
        "class H "
        "  public method M(): R "
        "    var d := new Cell(5); "
        "    return new R(d.Val); "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var r := h.M(); "
        "    Console.WriteLine(r.f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kReturnedCapture));
    BEZEL_EXPECT_TRUE(diagContains(r, "§28.3"));
}

// ===========================================================================
// REJECT — the `with` override, §9.7's "at construction and in `with`".
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           with_override_of_record_over_method_reference_rejected_9_7) {
    std::string src =
        "module P; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "record R(f: () -> int); "
        "class H "
        "  public method M(): R "
        "    var d := new Cell(5); "
        "    var b0 := new R(lambda() => 0); "
        "    var r := b0 with (f := d.Val); "
        "    return r; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var r := h.M(); "
        "    Console.WriteLine(r.f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kFnComponentStore));
    BEZEL_EXPECT_TRUE(diagContains(r, "it captures `d`"));
    BEZEL_EXPECT_TRUE(diagContains(r, kRuleCite));
}

// ===========================================================================
// REJECT — a method reference RETURNED over a plain (borrowing) parameter.
//
// §28.3's closure-capture escape: a returned closure that captures a plain
// (non-`owned`/`ref`/`out`/`scoped`) class/interface-typed parameter carries
// that parameter's source — "its source is this call, which the returned
// closure necessarily outlives". §28.3.8's closing paragraph: a method
// reference "is subject to the closure-escape rules above as if `obj` had
// been captured by an explicit lambda" — so the reference over the parameter
// takes the same path as `return lambda() => p.Val();`.
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           returned_method_reference_over_plain_parameter_rejected_28_3) {
    std::string src =
        "module P; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public method M(p: Cell): () -> int "
        "    return p.Val; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var c := new Cell(5); "
        "    var h := new H(); "
        "    var f := h.M(c); "
        "    Console.WriteLine(f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, "returned closure captures `p`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a plain (borrowing) parameter"));
}

// ===========================================================================
// REJECT — a method reference over the RECEIVER, RETURNED.
//
// §9.4 (v0.361): "a closure formed in the body — a lambda that names `this`,
// explicitly or through a bare member read resolving to the receiver, or a
// bound method reference over it (§27.6) — captures the fixed receiver value
// by copy"; and a class-typed receiver is captured BY REFERENCE (§27.6), so
// the reference's source set is non-empty and §28.3's sink rule rejects it at
// the return slot. The lambda twin `return lambda() => this.Get();` is
// rejected on the base with "closure returned from the method captures
// `this`" — the method reference must take that same path.
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           returned_method_reference_over_the_receiver_rejected_9_4) {
    std::string src =
        "module P; "
        "class H "
        "  public method Get(): int => 7; "
        "  public method M(): () -> int "
        "    return this.Get; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var f := h.M(); "
        "    Console.WriteLine(f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "closure returned from the method captures `this`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "§28.3 sink rule"));
}

// ===========================================================================
// REJECT — a HOLDER the method reference is bound to, then stored.
//
// §28.3.8 *Provenance* clause 6: "A **local or parameter** contributes, at
// each read, the union of the sets of the forms the flow analysis traces it
// to". `var f := d.Val;` therefore carries `d`'s source, and the store of
// `f` into the component is rejected exactly as the lambda twin's is.
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           record_component_store_of_holder_over_method_reference_rejected_9_7) {
    std::string src =
        "module P; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "record R(f: () -> int); "
        "class H "
        "  public method M(): R "
        "    var d := new Cell(5); "
        "    var f := d.Val; "
        "    var r := new R(f); "
        "    return r; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var r := h.M(); "
        "    Console.WriteLine(r.f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kFnComponentStore));
    BEZEL_EXPECT_TRUE(diagContains(r, "it carries a borrow of `d`"));
    BEZEL_EXPECT_TRUE(diagContains(r, kRuleCite));
}

// ===========================================================================
// REJECT — the FIELD sink over a PLAIN (borrowing) parameter.
//
// §28.3.8's sink rule: "While its source set is non-empty, a function value
// may not be stored in a field". A plain parameter's source is the call
// (§28.3.8 provenance clause 3), so the reference over it is capture-bearing
// and the field — which outlives the call — may not store it. The lambda
// spelling is rejected on the base with "closure stored in a field (`cb`)
// captures `p`, a plain (borrowing) parameter".
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           field_store_of_method_reference_over_plain_parameter_rejected_27_5) {
    std::string src =
        "module P; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public cb: () -> int := lambda() => 0; "
        "  public method M(p: Cell): int "
        "    cb := p.Val; "
        "    return 1; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var c := new Cell(5); "
        "    var h := new H(); "
        "    Console.WriteLine(h.M(c)); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "closure stored in a field (`cb`) captures `p`"));
}

// ===========================================================================
// REJECT — the `this`-receiver spelling, and the BARE method group.
//
// §9.4 (v0.361): a closure "that names `this`, explicitly or through a bare
// member read resolving to the receiver, or a bound method reference over it
// (§27.6) — captures the fixed receiver value by copy"; and a class- or
// interface-typed receiver is captured BY REFERENCE (§27.6), so the
// reference is capture-bearing. The lambda spelling is rejected on the base
// with "… it captures the receiver".
//
// MEASURED on the base: BOTH spellings compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           this_receiver_method_reference_in_record_component_rejected_9_7) {
    std::string src =
        "module P; "
        "record R(f: () -> int); "
        "class H "
        "  public method Get(): int => 7; "
        "  public method M(): R "
        "    return new R(this.Get); "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var r := h.M(); "
        "    Console.WriteLine(r.f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kFnComponentStore));
    BEZEL_EXPECT_TRUE(diagContains(r, "it captures the receiver"));
}

BEZEL_TEST(method_reference_record_component_capture_10510,
           bare_method_group_in_record_component_rejected_9_7) {
    std::string src =
        "module P; "
        "record R(f: () -> int); "
        "class H "
        "  public method Get(): int => 7; "
        "  public method M(): R "
        "    return new R(Get); "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var r := h.M(); "
        "    Console.WriteLine(r.f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kFnComponentStore));
    BEZEL_EXPECT_TRUE(diagContains(r, "it captures the receiver"));
}

// ===========================================================================
// BOUNDARY CONTROL — a method reference that never leaves its method is
// still ADMITTED, and the program runs clean.
//
// A method reference is a function value; it is CAPTURE-BEARING, but a
// capture-bearing function value is admitted everywhere a capture-free one
// is not required (§28.3.8's sink rule reaches the HOLDERS — a field, a
// collection, a record component, the return slot — not a local that never
// leaves the method). The method reference over the owned local `d` here is
// bound to a local, invoked inside the method, and never stored, so nothing
// outlives `d`'s scope.
//
// A BOUNDARY CONTROL (lane contract §7), one of the suite's two: r30-c1
// admits this program, so the row is green on the base. The check a corpus
// case cannot express is `assertNoLeak` over the program's 200 iterations.
//
// RED under the plausible wrong fix this unit's fix-forward names —
// rejecting the method-reference FORM over a scope-bound local altogether
// ("a method reference over a scope-bound local may not be formed"), which
// is the over-rejection a naive reading of §27.6 invites: the program is
// REJECTED at compile time, so the row fails — the program never runs.
//
// ORACLE. `runAotChecked` — the shipping AOT path under the ASan/LSan net
// (the checked oracle the neighbouring #9293 rows use; the row asserts a
// LEAK, which a plain `runAot` cannot see).
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           local_method_reference_that_never_escapes_still_admitted_9_7) {
    std::string src =
        "module P; "
        "class Cell "
        "  public static n: int := 0; "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; Cell.n := Cell.n + 1; end constructor; "
        "  destructor Cell.n := Cell.n - 1; end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public method M(): int "
        "    var d := new Cell(5); "
        "    var f := d.Val; "
        "    return f(); "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var acc := 0; "
        "    for var i in 0..<200 do "
        "      acc := acc + h.M(); "
        "    end; "
        "    Console.WriteLine(acc); "
        "    Console.WriteLine(Cell.n); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 × 5 — the value read through the method reference, 200 times.
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1000\n0\n"));
    assertNoLeak(r);
}

// ===========================================================================
// BOUNDARY CONTROL — a method reference over a VALUE-SHAPED receiver is
// admitted, and the program runs clean.
//
// §27.6 (v0.361): "the instance is captured at formation — by reference for
// class- or interface-typed receivers, BY COPY for value-shaped receivers — a
// record, an enum, a copyable choice, a non-owning inline array, a primitive,
// the unit value, and the two identity-free reference values, `string` and a
// function value". A value-shaped receiver is captured BY COPY, so the copy is
// taken at formation and the reference's source set is what a captured local
// of that type contributes (§28.3.8 *Provenance* clause 1): nothing where the
// type holds no borrows (§3.6) — so the reference is CAPTURE-FREE and goes
// wherever a capture-free function value goes (§9.4's receiver rule says the
// same for a closure over a value-kind receiver).
//
// So the reference over the record `d` may be RETURNED — the receiver's own
// lifetime is not its capture, and the copy it carries holds no borrow. The
// LAMBDA spelling of the same shape is a different function value (it
// captures `d` itself, the binding), so the two spellings differ HERE by
// design — §27.6's by-copy rule, not an asymmetry of the sink rule.
//
// A BOUNDARY CONTROL (lane contract §7), one of the suite's three: r30-c1
// admits this program, so the row is green on the base.
//
// RED under the plausible wrong fix this unit's fix-forward names — treating
// every receiver as captured by reference, which rejects the RETURNED
// reference over a value-shaped receiver ("a method reference over a
// scope-bound local may not be returned") — an over-rejection a naive reading
// of §27.6 invites.
//
// ORACLE. `runAotChecked` — the shipping AOT path under the ASan/LSan net.
// ===========================================================================
BEZEL_TEST(method_reference_record_component_capture_10510,
           value_shaped_receiver_reference_is_captured_by_copy_admitted_27_6) {
    std::string src =
        "module P; "
        "record Cell "
        "  public v: int; "
        "  public constructor(x: int) v := x; end constructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public method M(): () -> int "
        "    var d := new Cell(5); "
        "    return d.Val; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var f := h.M(); "
        "    Console.WriteLine(f()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
    assertNoLeak(r);
}
