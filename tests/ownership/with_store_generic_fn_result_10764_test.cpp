// Regression test for issue #10764 — a `with` store of a generic bare-`T`
// call result at a FUNCTION substitution FREED the closure.
//
// THE DEFECT.  §28.9 (v0.362) *Runtime-managed types*: a function-typed
// value is runtime-managed, and *Held while referenced*: a runtime-managed
// value is not reclaimed while any live location refers to it.  The record
// copy a `with` expression produces holds the replacement in one of its
// components (§9.5's `with` rules), so that component is such a live
// location and must hold a reference of its own.
//
// The value a `with` store puts there is not always a +1.  A generic method
// instantiated at a function type hands back a BARE-`T` result — a LEND of
// its parameter (§28.3 *Bare-type-parameter returns*, the caller-side clause:
// the callee mints no reference for a `T` it cannot see the type of; the
// shape the open issue #9239 tracks) — NOT the callee-minted +1 a
// non-generic function-typed return hands back.  So
// `K.Id<() -> int>(K.Seven)` is a borrow of its argument, and the argument's
// statement temp (K8.1, §28.3.11) gives its single reference back at the
// statement's end.
//
// On the base the `with` store took NO reference of its own, so the copy's
// component named a cell the statement temp then freed: the copy's call of
// the closure was a heap-use-after-free.
//
// MEASURED on the base (r30-c1 @ e1a7a4e7d) with the issue's own repro
// under `bezelc --sanitize=address`:
//
//   ==469874==ERROR: AddressSanitizer: heap-use-after-free on address 0x...
//   READ of size 8 ... #1 main
//   freed by thread T0 here: #1 bz_closure_release bezel_runtime_refcounting.cpp:1048
//   previously allocated by thread T0 here: #1 calloc ... main
//
// The base's own IR (BEZEL_DUMP_IR=1) shows the whole chain:
//
//   %19 = call ptr @calloc(i64 1, i64 64)        ; the K.Seven method-reference cell
//   store ptr %19, ptr %3                       ; the argument's statement TEMP
//   %27 = load ptr, ptr %2                      ; the generic call's LEND of it
//   store ptr %27, ptr %30                      ; <<< the `with` store: a BARE store
//   %proto.tmp4 = load ptr, ptr %3
//   call void @bz_closure_release(ptr %proto.tmp4)   ; <<< the temp frees the cell
//   ... %33 = load ptr, ptr %32                 ; r.F() -> the freed cell  => UAF
//
// THE FIX.  The `with` store takes a reference of its own for a
// function-typed component whose value carries none — the same take the
// construction site's store does (`new FnRec(...)` retains the component and
// the local's scope-end release gives it back).
//
// THE HARNESS, AND WHY THE UAF ROWS ARE LENIENT.  The `with` copy's own
// function-typed component is never released at scope end: that is the open
// issue #10505's "a `with` copy" row, and it is PRE-EXISTING on the base for
// every `with` position (the generated ownership oracle's sibling cells
// `fv__lam_cap__record_with__*` and `fv__mref_static__record_with__*` are
// `leak` on the base, and the base's own `with`-store of a NON-generic
// function-typed value leaks too).  It is not this row's subject, so the UAF
// rows run under the LENIENT harness (`runAotCheckedLenient`): the
// generated-code AddressSanitizer stays ACTIVE — a use-after-free still
// trips, and trips the row RED — while LeakSanitizer is off.  The CONTROL
// row at the end runs under the STRICT harness (`runAotChecked`, leaks on)
// and asserts the strict net on the shape that already holds its reference.
//
// Every row LOOPS (200 iterations inside the program, the house leak oracle),
// asserts the program's own output and exit code, and asserts that no
// AddressSanitizer error fired.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;
using bezel::test::runAotCheckedLenient;

namespace {

// NO AddressSanitizer error: the use-after-free the issue reports.  (The
// LeakSanitizer summary is NOT asserted absent — see the header: the `with`
// copy's own release gap is issue #10505's, and it is present on the base for
// every `with` position.)
void assertNoAddressSanitizerError(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "ERROR: AddressSanitizer"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "heap-use-after-free"));
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "double-free"));
}

// The program ran to completion: the sanitizer leg really ran (a toolchain
// SKIP fails the row instead of passing it silently), it exited normally with
// the program's own exit code and the exact expected output, and no
// AddressSanitizer error fired.
void expectRan(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    assertNoAddressSanitizerError(r);
}

// The class under test: a generic method `Id<T>` over a bare `T` — whose
// result is a LEND rather than a callee-minted +1 — and the record whose
// component the `with` store replaces.
const char* kFl =
    "class K "
    "  public static method Seven(): int => 7; "
    "  public static method Id<T>(a: T): T => a; "
    "end K; "
    "record FnRec(F: () -> int); ";

// THE REGRESSION ROW: the issue's own repro, verbatim in shape, amplified
// 200x (the house leak oracle).
//
// RED on the base (the heap-use-after-free above), GREEN with the fix.
BEZEL_TEST(with_store_generic_fn_result_10764,
           issue_repro_200_iterations_the_with_copy_keeps_the_closure_alive) {
    const std::string src =
        "module M; " + std::string(kFl) +
        "class Prog "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var r0 := new FnRec(K.Seven); "
        "      var r := r0 with(F := K.Id<() -> int>(K.Seven)); "
        "      t := t + r.F(); "
        "    end; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Prog;";
    expectRan(runAotCheckedLenient(src), 0, "1400\n");
}

// The NESTED-`with` sibling: the same generic result stored twice, the second
// `with` reading the first copy's component.  The second store must not free
// the cell the first copy names.
//
// RED on the base, GREEN with the fix.
BEZEL_TEST(with_store_generic_fn_result_10764,
           nested_with_200_iterations_the_inner_copy_keeps_the_closure_alive) {
    const std::string src =
        "module M; " + std::string(kFl) +
        "class Prog "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var r0 := new FnRec(K.Seven); "
        "      var r := r0 with(F := K.Id<() -> int>(K.Seven)) "
        "                  with(F := K.Id<() -> int>(K.Seven)); "
        "      t := t + r.F(); "
        "    end; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Prog;";
    expectRan(runAotCheckedLenient(src), 0, "1400\n");
}

// The FIELD-SOURCE sibling: the `with` source is a class field's record, not
// a local.  The copy still has to hold the closure of its own.
//
// RED on the base, GREEN with the fix.
BEZEL_TEST(with_store_generic_fn_result_10764,
           field_source_200_iterations_the_with_copy_keeps_the_closure_alive) {
    const std::string src =
        "module M; " + std::string(kFl) +
        "class Holder "
        "  public rec: FnRec; "
        "  public constructor(r: FnRec) rec := r; end constructor; "
        "end Holder; "
        "class Prog "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var h := new Holder(new FnRec(K.Seven)); "
        "      var r := h.rec with(F := K.Id<() -> int>(K.Seven)); "
        "      t := t + r.F(); "
        "    end; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Prog;";
    expectRan(runAotCheckedLenient(src), 0, "1400\n");
}

// THE BOUNDARY CONTROL — the CONSTRUCTOR sibling: the SAME generic call as a
// record's constructor argument.  The construction site's store already takes
// a reference of its own and the local's scope-end release gives it back, so
// this shape is GREEN on the base and GREEN with the fix, and it LEAKS
// NOTHING: this row runs under the STRICT harness (LeakSanitizer on) and
// asserts that too.  It is the control that shows the defect is the `with`
// store and NOT the generic result: a fix that changed the generic call's own
// convention (rather than the `with` store's) would move this row.
//
// GREEN on the base, GREEN with the fix.
BEZEL_TEST(with_store_generic_fn_result_10764,
           constructor_argument_200_iterations_the_record_keeps_the_closure_alive) {
    const std::string src =
        "module M; " + std::string(kFl) +
        "class Prog "
        "  public static method Main(): int "
        "    var t := 0; "
        "    for var i in 0..<200 do "
        "      var r := new FnRec(K.Id<() -> int>(K.Seven)); "
        "      t := t + r.F(); "
        "    end; "
        "    Console.WriteLine(t); "
        "    return 0; "
        "  end Main; "
        "end Prog;";
    const JitResult r = runAotChecked(src);
    expectRan(r, 0, "1400\n");
    // The strict net: the construction path holds its reference and gives it
    // back, so LeakSanitizer counted nothing.
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "ERROR: LeakSanitizer"));
}

}  // namespace
