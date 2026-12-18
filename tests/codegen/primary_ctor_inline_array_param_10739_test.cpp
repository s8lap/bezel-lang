// Regression tests for issue #10739 — spec §22.10 "Primary constructors",
// §15.4 "Collection literals", §15.1 "Inline arrays" (v0.361).
//
// THE DEFECT. A §22.10 primary-constructor parameter of INLINE-ARRAY type
// (`class C(a: [2]int)`) that a method body READS — so §22.10's capture rule
// makes it a compiler-generated private field — was never initialised from
// the construction argument when that argument was a COLLECTION LITERAL.
//
// The literal arm of §22.8 step 0 (`Emitter::storePrimaryCtorPositionalArgs`,
// src/codegen/LlvmBackend_Exprs2.cpp) materialized the literal with
// `materializeCollectionLiteralForArg`, the HEAP-collection materializer: it
// makes a `ptr` to a fresh heap collection. §15.1 makes `[N]T` a VALUE type —
// an aggregate built IN PLACE — so the heap materializer DECLINED the
// inline-array target, the value came back NULL, the store was skipped, and
// the captured field kept its calloc ZERO.
//
// MEASURED on the base (r30-c1 @ 2f3a2429b), the issue's repro verbatim:
//
//     n=0
//
// (`n` must be 19900: the loop sums `c.Len()` = `a[0]` = `k` over k = 0..199.)
//
// The `[2]string` twin SEGV'd, because the zero-filled field's first slot is
// a NULL string and `a[0].Length` dereferences it:
//
//     AddressSanitizer: SEGV on unknown address 0x000000000008
//         #0 bz$M.C$Len
//
// (the plain, uninstrumented run is rc 139.)
//
// THE FIX. The literal arm now builds the `[N x T]` aggregate IN PLACE for an
// inline-array target — zeroed first, then one store per element, the loop
// bounded by the declared extent, the aggregate loaded BY VALUE — which is the
// EXPLICIT-argument arm's own construction (`buildOrderedArgs`, #1382) and the
// field-initializer arm's own (`emitOwnFieldInit`). The element conversion is
// that pair's own (`coerceArrayElementToElementType`, §5.1, and
// `coerceToNullableSlot`, §7.2 / §15.1), an element of INTERFACE type is
// boxed (§8.6, #4317 / #4427), and the aggregate's LLVM type is the FIELD
// SLOT's own — the store below writes into that slot, so the two must agree
// exactly.
//
// The aggregate is a §15.1 VALUE type: it has no allocation of its own, so
// the scope-end disposal the heap-collection literal arm registers is NOT
// registered for it (the #10214 rule, stated for the omitted-default arm).
//
// THE FIX-FORWARD (round 2, after rev-m48 REJECTED d50de1242). The elements
// of the literal are the CALLER'S expressions — an enclosing-scope expression
// (§14.1 / §22.4, the #597 rule) — so they must be lowered under the CALLER's
// substitution, not under the NEW class's (`posSubst`, which the arm installs
// only to resolve the FIELD's own type). Round 1 lowered them under `posSubst`,
// and a generic call inside the literal in a GENERIC caller
// (`new C<U>([Id<U>(x), Id(y)])`) then came back typed for the wrong
// instantiation: bezelc died with "IR verification failed", a compile-time ICE
// on programs the BASE compiled and ran. Rows 9 and 10 are that shape (U =
// double with the parameter not read, U = string with it read).
//
// WHAT THIS FIX DOES NOT DO — the per-element reference discipline of an
// inline array whose elements are runtime-managed. A `[N]string` element is
// a reference (§28.9), and a class field holding one is expected to give it
// back at Dispose; the class disposer's string-field walk covers a `string`
// FIELD but not an inline-array FIELD's elements, so the strings a
// `[N]string` field holds are never released. That gap is PRE-EXISTING and
// INDEPENDENT of this issue: it is measured identically on the WORKING paths
// (a DECLARED field, an explicit constructor, a method argument), and it is
// reported separately. The row below that uses a CONSTANT literal is
// therefore leak-free — a constant string literal is not a heap allocation —
// and pins that this fix introduces no leak of its own.
//
// The same gap has an OWNING face (`[N owned]T?`), where the class disposer's
// owning-inline-array walk reads the field's type only from a DECLARED
// FieldDecl, so a §22.10 CAPTURED field is never walked and its elements are
// never released (a declared field's and an explicit constructor's ARE).
// MEASURED on this tip: `[2 owned]Res?` with a literal argument leaks 96 B /
// 6 allocs over 3 constructions and the destructor never runs, while the
// explicit-constructor twin leaks 0 — the one cell that is NOT shared with its
// siblings. The `[N]string]` cells (7290 B / 400 allocs over 200
// constructions) ARE shared: the declared-field, explicit-constructor and
// method-argument paths leak exactly as much. Both are separate defects of the
// class disposer, reported separately; no row here pins that shape, because
// the row's OWNERSHIP expectation belongs to the fix of that defect.
//
// Spec: §22.10 (primary constructors, capture rule), §22.8 step 0, §15.4
// (collection literals), §15.1 (inline arrays), §7.2 / §5.1 / §8.6,
// §28.9 (runtime-managed types), v0.361.

#include <iostream>
#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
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
// program's own exit code, and the EXACT expected output was produced. No
// sanitizer report of any kind (the base's SEGV is caught by the exit code
// as well as by the report text).
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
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

// ===========================================================================
// THE ISSUE'S OWN REPRO, VERBATIM (the program text of #10739).
//
// A `[2]int` primary-constructor parameter read in a method body. The
// expected total is 19900 (the sum of k over 0..<200).
// ===========================================================================
const char* kIssueRepro =
    "module M;\n"
    "public class C(a: [2]int)\n"
    "  public method Len(): int\n"
    "    return a[0];\n"
    "  end Len;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var c := new C([k, 1]);\n"
    "      n := n + c.Len();\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `[2]string` twin of the issue's repro, with a CONSTANT literal (the
// issue's `g_captured_param_noget_const.bzl`). The captured field's first
// slot is a string; on the base it was the calloc ZERO — a NULL string — so
// `a[0].Length` SEGV'd. The constant literal is not a heap allocation, so
// the row is leak-free and can sit on the CHECKED oracle.
const char* kStringConstLoop200 =
    "module M;\n"
    "public class C(a: [2]string)\n"
    "  public method Len(): int\n"
    "    return a[0].Length;\n"
    "  end Len;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var c := new C([\"x\", \"w\"]);\n"
    "      n := n + c.Len();\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The `[2]string` twin with an INTERPOLATED literal — the issue's named probe
// (`g_captured_param_noget.bzl`). The total is the sum of the interpolated
// strings' lengths: "x0".."x199" are 2, 3 or 4 characters long, so
// 10*2 + 90*3 + 100*4 = 690.
//
// This program LEAKS its interpolated strings ON THE TIP: the strings end up
// in a class field of inline-array type, and the class disposer's string-field
// walk does not reach an inline-array FIELD's elements. That gap is
// PRE-EXISTING and is shared VERBATIM by the WORKING paths (a declared field,
// an explicit constructor, a method argument), so this row is on the plain
// oracle and pins the VALUE and the ABSENCE OF THE CRASH — the crash is the
// issue's subject; the leak is a separate defect.
//
// On the BASE the program does not leak: the argument literal was dropped
// WHOLE (the interpolated strings were never built) and the captured field
// kept its calloc ZERO, so `a[0].Length` SEGV'd instead.
const char* kStringInterpLoop200 =
    "module M;\n"
    "public class C(a: [2]string)\n"
    "  public method Len(): int\n"
    "    return a[0].Length;\n"
    "  end Len;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var c := new C([$\"x{k}\", \"w\"]);\n"
    "      n := n + c.Len();\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A `[2]double` element: §5.1's numeric element conversion. The total is
// 0.5 + 1.5 + 2.5 = 4.5.
const char* kDoubleLoop =
    "module M;\n"
    "public class C(a: [2]double)\n"
    "  public method First(): double\n"
    "    return a[0];\n"
    "  end First;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := 0.0;\n"
    "    for var k in 0..<3 do\n"
    "      var c := new C([k + 0.5, 1.25]);\n"
    "      n := n + c.First();\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A `[2]record` element: a value-typed record (§3.2) stored inline. The
// total is 0 + 1 + 2 = 3.
const char* kRecordElemLoop =
    "module M;\n"
    "public record R(X: int, Y: int);\n"
    "public class C(a: [2]R)\n"
    "  public method First(): int\n"
    "    return a[0].X;\n"
    "  end First;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<3 do\n"
    "      var c := new C([new R(k, 1), new R(2, 3)]);\n"
    "      n := n + c.First();\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A GENERIC class `C<T>(a: [2]T)` at T = int: the aggregate's element type
// is the SUBSTITUTED one (§14.1), so the slot is `[2 x i32]` and not the
// erased placeholder. The total is 0 + 1 + 2 = 3.
const char* kGenericIntLoop =
    "module M;\n"
    "public class C<T>(a: [2]T)\n"
    "  public method First(): T\n"
    "    return a[0];\n"
    "  end First;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<3 do\n"
    "      var c := new C<int>([k, 1]);\n"
    "      n := n + c.First();\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same generic class at T = string: the slot is `[2 x ptr]`, so a
// string element is a runtime-managed reference (§28.9) read back through
// the field. The total is 2 + 2 + 2 = 6.
const char* kGenericStringLoop =
    "module M;\n"
    "public class C<T>(a: [2]T)\n"
    "  public method First(): T\n"
    "    return a[0];\n"
    "  end First;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<3 do\n"
    "      var c := new C<string>([\"ab\", \"cd\"]);\n"
    "      n := n + c.First().Length;\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A parameter READ in a method body AND PASSED ON: the method returns the
// captured field BY VALUE (§15.1: the aggregate is copied), so the value
// that leaves the method is the one the construction argument carried. The
// total is 200 (the constant literal's length, once per iteration).
const char* kReadAndPassedOnLoop =
    "module M;\n"
    "public class C(a: [2]string)\n"
    "  public method Get(): [2]string\n"
    "    return a;\n"
    "  end Get;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      var c := new C([\"x\", \"w\"]);\n"
    "      var v := c.Get();\n"
    "      n := n + v[0].Length;\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A GENERIC CALLER whose literal holds a GENERIC CALL: `Run<U>` builds
// `new C<U>([Id<U>(x), Id(y)])`, so the literal's ELEMENTS are the CALLER'S
// expressions — an enclosing-scope expression, and §14.1 / §22.4 require them
// to be lowered under the CALLER's substitution (the #597 rule the argument
// arm of `storePrimaryCtorPositionalArgs` follows). The parameter is NOT read,
// so only the COMPILATION of that call is under test here. The total is
// 200 × int(1.5 × 2.0) = 200 × 3 = 600.
//
// On the tip of round 1 (d50de1242, REJECTED by rev-m48) this program did not
// COMPILE: the elements were lowered under the NEW class's substitution, so
// `Id<U>(x)` came back typed for the wrong instantiation and bezelc died with
// "IR verification failed" — a compile-time ICE the base did not have (the
// base dropped the literal whole, so the elements were never lowered).
const char* kGenericCallerDoubleLoop =
    "module M;\n"
    "public class C<T>(a: [2]T)\n"
    "  public method Z(): int\n"
    "    return 1;\n"
    "  end Z;\n"
    "end C;\n"
    "public class Program\n"
    "  private static method Id<W>(v: W): W\n"
    "    return v;\n"
    "  end Id;\n"
    "  private static method Run<U>(x: U, y: U): U\n"
    "    var c := new C<U>([Id<U>(x), Id(y)]);\n"
    "    return x;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      n := n + int(Run<double>(1.5, 2.5) * 2.0);\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same GENERIC CALLER shape with the parameter READ and U = string: the
// method body reads the captured field (`c.First()`), so the field's content
// is under test as well as the compilation. The total is 200 × 2 = 400 (the
// length of the first element "ab").
//
// The row is on the CHECKED oracle: this shape is LEAK-FREE (the elements are
// CONSTANT strings, so there is no heap allocation to give back — measured
// under ASan/LSan: no leak summary), so the row pins the value AND the absence
// of a leak. (The shapes whose elements are INTERPOLATED strings do leak —
// the PRE-EXISTING inline-array-field string gap, D1, which the declared-field,
// explicit-constructor and method-argument paths share verbatim; those rows
// are on the plain oracle.)
const char* kGenericCallerStringLoop =
    "module M;\n"
    "public class C<T>(a: [2]T)\n"
    "  public method First(): T\n"
    "    return a[0];\n"
    "  end First;\n"
    "end C;\n"
    "public class Program\n"
    "  private static method Id<W>(v: W): W\n"
    "    return v;\n"
    "  end Id;\n"
    "  private static method Run<U>(x: U, y: U): int\n"
    "    var c := new C<U>([Id(x), Id(y)]);\n"
    "    return c.First().ToString().Length;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    var n := 0;\n"
    "    for var k in 0..<200 do\n"
    "      n := n + Run<string>(\"ab\", \"cd\");\n"
    "    end;\n"
    "    Console.WriteLine($\"n={n}\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO.
//
// Base (r30-c1 @ 2f3a2429b): "n=0" — the captured field kept its calloc
// ZERO, so the method read 0 where the argument's first element is `k`.
// Fixed: "n=19900".
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           issue_repro_the_captured_parameter_reads_back_the_argument) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0, "n=19900\n");
}

// ===========================================================================
// ROW 2 — THE `[2]string` TWIN, CONSTANT LITERAL, LOOPED 200×, ON THE CHECKED
// ORACLE.
//
// Base: the captured field's first slot was a NULL string, so `a[0].Length`
// SEGV'd (ASan: "SEGV on unknown address 0x000000000008"; the plain run is
// rc 139). Fixed: the field holds the literal's strings and the total is
// 200 (the constant literal's length, once per iteration).
//
// The row is on the CHECKED oracle (tests/README.md: a leak row must be on
// `runAotChecked` — `runAot` does not leak-check). The constant literal is
// not a heap allocation, so the row pins that this fix introduces no leak.
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           string_element_constant_literal_is_initialized_and_leak_free) {
    JitResult r = runAotChecked(kStringConstLoop200);
    didNotCrash(r, 0, "n=200\n");
    assertNoLeak(r);
}

// ===========================================================================
// ROW 3 — THE ISSUE'S NAMED `[2]string` PROBE (the INTERPOLATED literal).
//
// Base: SEGV (the NULL string). Fixed: the total is 690. The program leaks
// its interpolated strings — a PRE-EXISTING gap the WORKING paths share
// verbatim (see the row's comment above), so this row is on the plain
// oracle and pins the VALUE and the absence of the crash.
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           string_element_interpolated_literal_is_initialized) {
    JitResult r = runAot(kStringInterpLoop200);
    didNotCrash(r, 0, "n=690\n");
}

// ===========================================================================
// ROW 4 — A `[2]double` ELEMENT (§5.1's numeric element conversion).
//
// Base: "n=0" — the extent was right and the CONTENT was zeros. Fixed:
// "n=4.5".
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           double_element_is_initialized) {
    JitResult r = runAot(kDoubleLoop);
    didNotCrash(r, 0, "n=4.5\n");
}

// ===========================================================================
// ROW 5 — A `[2]record` ELEMENT (a value-typed record stored inline).
//
// Base: "n=0". Fixed: "n=3".
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           record_element_is_initialized) {
    JitResult r = runAot(kRecordElemLoop);
    didNotCrash(r, 0, "n=3\n");
}

// ===========================================================================
// ROW 6 — A GENERIC CLASS `C<T>(a: [2]T)` AT T = int.
//
// Base: "n=0" — the erased placeholder's slot kept its zero. Fixed: "n=3".
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           generic_class_int_element_is_initialized) {
    JitResult r = runAot(kGenericIntLoop);
    didNotCrash(r, 0, "n=3\n");
}

// ===========================================================================
// ROW 7 — THE SAME GENERIC CLASS AT T = string.
//
// Base: SEGV — the slot's first element was a NULL string. Fixed: "n=6".
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           generic_class_string_element_is_initialized) {
    JitResult r = runAot(kGenericStringLoop);
    didNotCrash(r, 0, "n=6\n");
}

// ===========================================================================
// ROW 8 — A PARAMETER READ IN A METHOD BODY AND PASSED ON (the method
// returns the captured field BY VALUE).
//
// Base: SEGV — the returned aggregate's first slot was a NULL string.
// Fixed: "n=200".
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           parameter_read_in_a_method_and_passed_on_is_initialized) {
    JitResult r = runAot(kReadAndPassedOnLoop);
    didNotCrash(r, 0, "n=200\n");
}

// ===========================================================================
// ROW 9 — A GENERIC CALLER WITH A GENERIC CALL INSIDE THE LITERAL, U = double,
// THE PARAMETER NOT READ.
//
// Round 1 (d50de1242, REJECTED by rev-m48): the literal's elements were
// lowered under the NEW class's substitution, so this program did not COMPILE
// ("IR verification failed"). The base compiled it ("n=600" — the base dropped
// the literal whole, so the elements were never lowered).
// Fixed: "n=600".
//
// THIS ROW IS BASE-GREEN BY CONSTRUCTION — it is the REGRESSION row for round
// 1, not a base-RED row: the base compiled and ran this program correctly, so
// it pins that the fix-forward keeps it that way (and that the fix does not
// make it wrong). Row 10 is the base-RED twin (the parameter READ).
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           generic_caller_with_a_generic_call_in_the_literal_compiles) {
    JitResult r = runAot(kGenericCallerDoubleLoop);
    didNotCrash(r, 0, "n=600\n");
}

// ===========================================================================
// ROW 10 — THE SAME GENERIC CALLER SHAPE WITH THE PARAMETER READ, U = string.
//
// Round 1: the same compile-time ICE. The base: SEGV — the captured field kept
// its calloc ZERO, so `c.First()` returned a NULL string.
// Fixed: "n=400".
//
// The row is on the CHECKED oracle (the shape is leak-free — the elements are
// constant strings), so it pins the value AND the absence of a leak.
// ===========================================================================
BEZEL_TEST(primary_ctor_inline_array_param_10739,
           generic_caller_with_a_generic_call_and_a_read_parameter) {
    JitResult r = runAotChecked(kGenericCallerStringLoop);
    didNotCrash(r, 0, "n=400\n");
    assertNoLeak(r);
}
