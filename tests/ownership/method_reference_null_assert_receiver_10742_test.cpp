// Spec-derived regression test for issue #10742 — a BOUND METHOD REFERENCE
// over a NULL-ASSERTED receiver (`d!.Val`) was ADMITTED at a record sink
// where its LAMBDA twin is rejected: the parity gap #10510's fix left.
//
// §7.8 (v0.361) — null-forgiving (`!`):
//   "`x!` asserts non-nullness. If `x` is null at runtime,
//    `NullReferenceException` is raised. The result is the non-nullable form
//    of the expression."
//   So `d!` narrows the receiver's TYPE and reads the SAME place — the
//   binding `d`. It is not a new value and not a temporary.
//
// §27.6 (v0.361) — method references:
//   "the instance is captured at formation — by reference for class- or
//    interface-typed receivers, by copy for value-shaped receivers".
//
// §28.3.8 (v0.361) — *Provenance* clause 2:
//   "A **method reference** contributes its bound receiver's source, as a
//    capture … a static method reference carries the empty set."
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
// THE DEFECT (MEASURED on r30-c1 @ 51ef547dac, this unit's base). The
// issue's own program,
//
//   public method T(): RR
//     var d: Cell? := new Cell(5); return new RR(d!.Val);
//   end T;
//
// compiled CLEAN — the record's function-typed component `f` holds a bound
// method reference over `d`, and the record escapes the method, so the
// reference reads the disposed `d` (a heap-use-after-free). The LAMBDA
// spelling of the same function value — `new RR(lambda() => d!.Val())` —
// was rejected on the same base with
//
//   "a capture-bearing function value may not be stored in the record
//    component `f` — it captures `d`, an owned scope-bound local whose source
//    is disposed at the end of its scope"
//
// The spelling was the only difference, and §7.8 says `d!` reads the same
// place `d` does — so the two spellings are the SAME function value.
//
// THE ROOT CAUSE (MEASURED). The sink rule's reader of a function value's
// source set, `MethodOwnership::methodReferenceCaptureId`
// (src/ownership/Ownership_Checks.cpp), peels the receiver's BASE through
// the member, index and null-conditional chains above it and then requires
// the base to be an `IdentifierExpr`. `d!` is an `ast::PostfixBangExpr` —
// not in that peel list — so the reader answered "this is not a receiver
// that is a plain binding read", the method reference carried the EMPTY
// source set, and the compiler read the two spellings of the SAME function
// value differently. #10510 (`d502de89b`) closed the gap for the plain
// receiver (`d.Val`) and left the `!` receiver out.
//
// THE FIX peels the null-forgiving `!` too, so the receiver of `d!.Val` is
// read as the binding `d` — and the method-reference spelling is rejected at
// every sink its lambda twin is rejected at, with the SAME diagnostic.
//
// The base-green controls (a method reference over a VALUE-SHAPED
// null-asserted receiver — captured BY COPY per §27.6 — and the
// null-asserted method reference that never leaves its method) travel to the
// conformance corpus with the spec sentence that decides them — see the
// producer's corpus-candidates/.
//
// per §7.8, §27.6, §28.3.8, §9.7, v0.361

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
// REJECT — the issue's own repro: the record component at CONSTRUCTION over
// a NULL-ASSERTED local receiver (§9.7 / §28.3.8).
//
// MEASURED on the base: the program compiled CLEAN (rc 0) and the record
// escaped with the reference over the disposed `d`.
//
// The lambda spelling of the same function value is rejected on the base
// with the SAME diagnostic — the row pins that the method reference now
// takes that path.
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           record_component_store_over_null_asserted_local_rejected_9_7) {
    std::string src =
        "module P; "
        "type Fn := () -> int; "
        "class Cell "
        "  public static n: int := 0; "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; Cell.n := Cell.n + 1; end constructor; "
        "  destructor Cell.n := Cell.n - 1; end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "record R(f: Fn); "
        "class H "
        "  public method M(): R "
        "    var d: Cell? := new Cell(5); "
        "    var r := new R(d!.Val); "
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
// REJECT — the DIRECT-return twin of the row above: `return new R(d!.Val);`.
//
// §28.3.8's sink rule reaches the RETURN: "… may not be returned from the
// enclosing method". The lambda spelling is rejected on the base with
// "returned closure captures `d` whose source is disposed at scope end"; the
// method reference must take the same path (and the same diagnostic).
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           direct_return_of_record_over_null_asserted_method_reference_rejected_28_3) {
    std::string src =
        "module P; "
        "type Fn := () -> int; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "record R(f: Fn); "
        "class H "
        "  public method M(): R "
        "    var d: Cell? := new Cell(5); "
        "    return new R(d!.Val); "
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
    BEZEL_EXPECT_TRUE(diagContains(r, "use-after-dispose"));
}

// ===========================================================================
// REJECT — the PARENTHESISED spelling of the same shape: `(d)!.Val`.
//
// §7.8: "`x!` asserts non-nullness … the result is the non-nullable form of
// the expression". Source-level parentheses only group the parse (the
// grammar has no parenthesised-expression node), so `(d)!.Val` IS the shape
// `d!.Val` — and the row pins that the two spellings are read alike.
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           record_component_store_over_parenthesised_null_asserted_local_rejected_9_7) {
    std::string src =
        "module P; "
        "type Fn := () -> int; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "record R(f: Fn); "
        "class H "
        "  public method M(): R "
        "    var d: Cell? := new Cell(5); "
        "    var r := new R((d)!.Val); "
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
}

// ===========================================================================
// REJECT — the PARAMETER receiver: `d: Cell?`, the method reference
// `d!.Val` RETURNED from the enclosing method.
//
// §27.5 / §28.3 (v0.361): a plain (borrowing) parameter's source is the
// CALL, which the returned closure outlives. §28.3.8 clause 2 reads the
// method reference's set off the receiver, so the `!` receiver is the
// parameter `d` and the reference carries the parameter's source.
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           returned_method_reference_over_null_asserted_parameter_rejected_28_3) {
    std::string src =
        "module P; "
        "type Fn := () -> int; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public method M(d: Cell?): Fn "
        "    return d!.Val; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var c := new Cell(5); "
        "    Console.WriteLine(h.M(c)()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, "returned closure captures `d`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a plain (borrowing) parameter"));
}

// ===========================================================================
// REJECT — the FIELD sink over the same PARAMETER receiver.
//
// §28.3.8's sink rule: "… a function value may not be stored in a field …".
// The lambda spelling is rejected on the base with "closure stored in a field
// (`cb`) captures `d`, a plain (borrowing) parameter"; the method reference
// must take the same path.
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           field_store_over_null_asserted_parameter_rejected_27_5) {
    std::string src =
        "module P; "
        "type Fn := () -> int; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public cb: Fn; "
        "  public constructor() this.cb := lambda() => 0; end constructor; "
        "  public method M(d: Cell?): int "
        "    this.cb := d!.Val; "
        "    return 0; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var c := new Cell(5); "
        "    return h.M(c); "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "closure stored in a field (`cb`) captures `d`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a plain (borrowing) parameter"));
}

// ===========================================================================
// REJECT — the PROPERTY sink over the same PARAMETER receiver.
//
// §28.3.8's sink rule: "… in a property or indexer …".
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           property_store_over_null_asserted_parameter_rejected_27_5) {
    std::string src =
        "module P; "
        "type Fn := () -> int; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public P: Fn; "
        "  public constructor() this.P := lambda() => 0; end constructor; "
        "  public method M(d: Cell?): int "
        "    this.P := d!.Val; "
        "    return 0; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var c := new Cell(5); "
        "    return h.M(c); "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "closure stored in a field (`P`) captures `d`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a plain (borrowing) parameter"));
}

// ===========================================================================
// REJECT — the `out`-PARAMETER sink over the same PARAMETER receiver.
//
// §28.3.8's sink rule: "… or through an `out` or `ref` parameter …".
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           out_parameter_store_over_null_asserted_parameter_rejected_28_3) {
    std::string src =
        "module P; "
        "type Fn := () -> int; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public method M(d: Cell?, out o: Fn): int "
        "    o := d!.Val; "
        "    return 0; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    var c := new Cell(5); "
        "    var f: Fn := lambda() => 0; "
        "    return h.M(c, f); "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagContains(r, "closure written through `o` captures `d`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a plain (borrowing) parameter"));
}

// ===========================================================================
// REJECT — the ALIAS receiver: `var d0: Cell? := new Cell(5); var d := d0;`
// and the method reference `d!.Val` returned from the enclosing method.
//
// §28.3.8 *Provenance* clause 1 (v0.361): a captured local contributes the
// source of the binding it borrows from — "`var b := t;` is a borrow", so
// the closure carries `t`'s source. The method reference's set is read off
// the same receiver, so the alias carries `d0`'s source.
//
// MEASURED on the base: the program compiled CLEAN.
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           returned_method_reference_over_null_asserted_local_alias_rejected_28_3) {
    std::string src =
        "module P; "
        "type Fn := () -> int; "
        "class Cell "
        "  public v: int; "
        "  public constructor(x: int) this.v := x; end constructor; "
        "  destructor end destructor; "
        "  public method Val(): int => v; "
        "end Cell; "
        "class H "
        "  public method M(): Fn "
        "    var d0: Cell? := new Cell(5); "
        "    var d := d0; "
        "    return d!.Val; "
        "  end M; "
        "end H; "
        "public class Program "
        "  public static method Main(): int "
        "    var h := new H(); "
        "    Console.WriteLine(h.M()()); "
        "    return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, "returned closure captures `d`"));
    BEZEL_EXPECT_TRUE(diagContains(r, "a borrow of `d0`"));
}

// ===========================================================================
// BOUNDARY CONTROL — a null-asserted method reference that never leaves its
// method is still ADMITTED, and the program runs clean.
//
// A method reference is a function value; over a class-typed receiver it is
// CAPTURE-BEARING (§27.6), but §28.3.8's sink rule reaches the HOLDERS —
// a field, a collection, a record component, the return slot — not a local
// that never leaves the method. The null-asserted method reference over the
// owned local `d` here is bound to a local, invoked inside the method, and
// never stored, so nothing outlives `d`'s scope.
//
// A BOUNDARY CONTROL (lane contract §7), one of the suite's two: r30-c1
// admits this program, so the row is green on the base. The check a corpus
// case cannot express is `assertNoLeak` over the program's 200 iterations.
//
// RED under the plausible wrong fix this unit's fix-forward names —
// rejecting the method-reference FORM over a null-asserted receiver
// altogether ("a method reference over a null-asserted receiver may not be
// formed"), which is the over-rejection a naive reading of §27.6 invites:
// the program is REJECTED at compile time, so the row fails — the program
// never runs.
//
// ORACLE. `runAotChecked` — the shipping AOT path under the ASan/LSan net
// (the checked oracle the neighbouring #10510 row uses; the row asserts a
// LEAK, which a plain `runAot` cannot see).
// ===========================================================================
BEZEL_TEST(method_reference_null_assert_receiver_10742,
           local_null_asserted_method_reference_that_never_escapes_still_admitted_9_7) {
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
        "    var d: Cell? := new Cell(5); "
        "    var f := d!.Val; "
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
    assertNoLeak(r);
}
