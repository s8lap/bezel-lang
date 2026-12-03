// Regression tests for issue #10173 — §28.3.11 "Unbound owned temporaries",
// §28.3 "A callee that stores a plain argument", §28.9 and §28.11 (v0.361).
//
// THE DEFECT. An `Array<T>` built by the CONSTRUCTOR form
// (`new Array<int>(2, 500)`) and passed straight to a BORROW-state parameter
// was never discharged: the array's own storage leaked. MEASURED on the base
// (r30-c1 @ 6ecd335bc), the issue's repro verbatim, under
// `BEZEL_AOT_FORCE_SANITIZE=address`:
//
//     ctor-count=2 v=500
//     Direct leak of 112 byte(s) in 1 object(s) allocated from:
//         #1 bz_array_alloc_count_n src/runtime/bezel_runtime_collections.cpp:559:30
//     Indirect leak of 8 byte(s) in 1 object(s) allocated from:
//         #1 bz_array_alloc_count_n src/runtime/bezel_runtime_collections.cpp:564:21
//     SUMMARY: AddressSanitizer: 120 byte(s) leaked in 2 allocation(s).
//
// THE TWINS ARE CLEAN on the same compiler, and they are the control that
// names the defect's shape:
//   * the COLLECTION-LITERAL twin — `new Box<Array<int>>([500, 7])` — is clean
//     (the literal is materialized by the call-argument path's own arm, which
//     registers the discharge);
//   * the CLASS twin — `new Box<Item>(new Item())` — is clean (the
//     class-instance arm registers the discharge).
// So the leak was specific to the ARRAY built by the CONSTRUCTOR form, and the
// question the issue asks — "how does the call site discharge those two owned
// temporaries and why is the `new Array<T>(n, v)` temporary not registered the
// same way" — has the answer below.
//
// THE LAYER. The call site is `buildOrderedArgs` (LlvmBackend_Assign.cpp). It
// registers a discharge for a fresh owned temporary passed to a borrow-state
// formal in TWO shapes: the class-instance arm (a heap CLASS — the `Item`
// twin) and the collection-LITERAL arm (a materialized literal — the
// `[500, 7]` twin). A builtin COLLECTION built by `new` reached NEITHER: the
// class arm's `isClassInstance` test reads the RESULT TYPE's kind, and every
// builtin collection is DECLARATION-LESS (§4.4–§4.11 declare them without a
// TypeDecl), so it answered false; and the literal arm is a separate
// materialization a `new` never enters. The ownership pass agrees the value
// is owed: `producerState` classifies a `new` of a builtin collection as
// `Owned` (Ownership.cpp's `new` arm — a declaration-less builtin collection
// is neither a value type nor a reserved value builtin, so the arm falls
// through to `Owned`).
//
// THE FIX. The call-argument path gains the missing face: a `new` of a plain
// builtin collection at a PLAIN (borrow-state) formal is registered as an
// unbound owned temporary and discharged at scope end, through the
// collection's own release (the runtime free plus the §28.11 element
// disposer) — never through a vtable dispatch, which on a `bz_array_t*` would
// be a WILD JUMP.
//
// THE BOUNDARY. Scope end, on both the normal and the unwind edges — the
// boundary the class-instance arm (#1019) and the literal arm already use for
// this same obligation, and the one that keeps the CALLER's own later reads
// alive. §28.3's *A callee that stores a plain argument* makes the callee's
// store a borrow that "dangles from the boundary on", so the value must
// outlive the call; the class twin's own emitted disposal sits there, and the
// literal twin's `b1.Get()` read in the NEXT statement is only sound because
// the literal's discharge is a scope-end one.
//
// THE SPEC'S BOUNDARY is the FULL EXPRESSION's end (§28.3.11 rule 1) and the
// scope end is LATER than that; the fidelity gap is tracked, for every face
// of this obligation, at #5294. These rows follow the two siblings' boundary
// rather than the spec text, so the three faces cannot drift — and ROW 1's
// value oracle (the `b2.Get()` read AFTER the call) is exactly what a
// K8-boundary discharge would turn into a `DisposedAccessException`. #5294's
// fix-forward moves all three faces together.
//
// EVERY ROW IS ON THE CHECKED ORACLE (`runAotChecked`): a leak row must be on
// it — `runAot` does not leak-check (tests/README.md), so a leak row there
// would pass on BOTH sides of its fix.

#include <iostream>
#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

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

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code, and the EXACT expected output was produced.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The issue's own repro, VERBATIM (the program text of #10173).
//
// The `ctor-count` / `v` lines are the VALUE oracle: the array the
// constructor form built must still be readable through the callee's stored
// borrow AFTER the call — a fix that discharged the temporary at the CALL's
// boundary instead of at scope end would turn this row into a
// heap-use-after-free, which is the trap this row exists to close.
const char* kIssueRepro =
    "module Conf;\n"
    "public class Box<T>\n"
    "  protected _t: T;\n"
    "  public constructor(t: T) _t := t; end constructor;\n"
    "  public method Get(): T => _t;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var b2 := new Box<Array<int>>(new Array<int>(2, 500));\n"
    "    var a2 := b2.Get();\n"
    "    Console.WriteLine(\"ctor-count=\" + a2.Count.ToString() + \" v=\" + "
    "a2[0].ToString());\n"
    "  end Main;\n"
    "end Program;\n";

// The 200× loop: each iteration builds a fresh `Array<int>` by the
// CONSTRUCTOR form and hands it to the borrow-state parameter, so 200
// arrays' backing (112 B) + header (8 B) would leak on the base — 24 000 B
// in 400 allocations. A one-shot leak repro can hide under the sanitizer's
// noise; the loop is what makes the row decisive.
const char* kLoop200 =
    "module Conf;\n"
    "public class Box<T>\n"
    "  protected _t: T;\n"
    "  public constructor(t: T) _t := t; end constructor;\n"
    "  public method Get(): T => _t;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var b := new Box<Array<int>>(new Array<int>(2, 500));\n"
    "      total := total + b.Get().Count;\n"
    "    end;\n"
    "    Console.WriteLine(\"loop-total=\" + total.ToString());\n"
    "  end Main;\n"
    "end Program;\n";

// The same shape at a PLAIN METHOD's borrow-state parameter — the formal is
// the concrete `Array<int>` rather than a generic constructor's `T`, so the
// discharge cannot come from the generic-constructor path.
const char* kPlainMethod =
    "module Conf;\n"
    "public class Sink\n"
    "  public method Take(a: Array<int>): int => a.Count;\n"
    "end Sink;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var s := new Sink();\n"
    "    Console.WriteLine(\"taken=\" + "
    "s.Take(new Array<int>(2, 500)).ToString());\n"
    "  end Main;\n"
    "end Program;\n";

// The STRING-element twin: an `Array<string>`'s slots each hold a §28.11
// runtime-managed reference, so the discharge must give one back PER SLOT
// (`buildCollectionTempDisposal`'s element disposer). A fix that freed the
// backing with a NULL disposer would leave the strings' +1 references
// stranded — a leak this row catches, with the element release as the
// discriminator.
const char* kStringElement =
    "module Conf;\n"
    "public class Box<T>\n"
    "  protected _t: T;\n"
    "  public constructor(t: T) _t := t; end constructor;\n"
    "  public method Get(): T => _t;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Main()\n"
    "    var b := new Box<Array<string>>(new Array<string>(2, \"x\"));\n"
    "    var a := b.Get();\n"
    "    Console.WriteLine(\"str-count=\" + a.Count.ToString() + \" v=\" + "
    "a[0]);\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO.
//
// Base (r30-c1 @ 6ecd335bc): "ctor-count=2 v=500" and
// "SUMMARY: AddressSanitizer: 120 byte(s) leaked in 2 allocation(s)".
// Fixed: the same output and NO leak.
// ===========================================================================
BEZEL_TEST(producer_temporaries_10173,
           array_ctor_arg_at_borrow_param_is_discharged) {
    JitResult r = runAotChecked(kIssueRepro);
    didNotCrash(r, 0, "ctor-count=2 v=500\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 2 — THE SAME CONSTRUCTION LOOPED 200×.
//
// The loop is what makes the leak decisive: 200 × (112 B backing + 8 B
// header) = 24 000 B in 400 allocations on the base. The printed TOTAL is the
// value oracle (200 × 2 elements = 400).
// ===========================================================================
BEZEL_TEST(producer_temporaries_10173,
           new_array_ctor_arg_loop_200x_is_leak_free) {
    JitResult r = runAotChecked(kLoop200);
    didNotCrash(r, 0, "loop-total=400\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 3 — THE SAME SHAPE AT A PLAIN METHOD'S BORROW-STATE PARAMETER.
//
// The formal is the concrete `Array<int>`, so the argument's discharge
// cannot ride on the generic-constructor path. The value oracle is the
// callee's own read of the borrowed array (`a.Count`).
// ===========================================================================
BEZEL_TEST(producer_temporaries_10173,
           new_array_ctor_arg_at_plain_method_borrow_param_is_discharged) {
    JitResult r = runAotChecked(kPlainMethod);
    didNotCrash(r, 0, "taken=2\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 4 — THE STRING-ELEMENT TWIN.
//
// `Array<string>`'s slots each hold a §28.11 runtime-managed reference, so
// the discharge must release one PER SLOT. This is the row that catches a
// fix which frees the backing with a NULL element disposer.
// ===========================================================================
BEZEL_TEST(producer_temporaries_10173,
           new_array_string_ctor_arg_releases_its_element_references) {
    JitResult r = runAotChecked(kStringElement);
    didNotCrash(r, 0, "str-count=2 v=x\n");
    assertNoLeak(r);
}
