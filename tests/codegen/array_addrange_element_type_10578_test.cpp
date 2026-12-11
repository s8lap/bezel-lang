// Codegen — `Array<T>.AddRange(items: IEnumerable<T>)` over an ARRAY-BACKED
// source whose element type differs from `T` was ADMITTED and misread the
// source's bytes at the receiver's stride. Issue #10578.
//
// AUTHORITY. stdlib §4.4 (v0.240) declares on `Array<T>`, verbatim:
//
//     public method AddRange(items: IEnumerable<T>);
//
// The parameter is `IEnumerable<T>`, NOT `Array<T>` — so the source's element
// type IS the receiver's element type, and a source whose element type differs
// is ILL-TYPED. Spec §12.9 (Variance, v0.361) says what an `IEnumerable<S>`
// may be at an `IEnumerable<T>` position: "Variance applies only when the type
// argument is a reference type. … For value-typed T, the only legal assignment
// of `IEnumerable<T>` is to `IEnumerable<T>` itself or to `Object`." So
// `Array<int>` is NOT an `IEnumerable<double>`, and `Array<long>` is NOT an
// `IEnumerable<double>`.
//
// THE DEFECT. Sema has no method model for the builtin collections (they have
// no `TypeSymbol`), so the ill-typed call is ADMITTED unchecked and reaches
// codegen. `tryLowerCollectionInstanceCall`'s `AddRange` arm
// (src/codegen/LlvmBackend_Calls.cpp) then took its RAW path for an
// array-backed source and copied the SOURCE's element slots into the
// receiver's slots BYTE-WISE, at the RECEIVER's element stride
// (`bz_array_ptr_at(other, idx, esz)` + `bz_array_add(recv, ep, esz)`). The
// bytes copied are the SOURCE's encoding and the receiver's slot reads them
// back as the RECEIVER's element type.
//
// MEASURED on the base (r30-c1, b5f331eff), `build/bezelc`:
//
//   `Array<double>.AddRange(Array<int>)`   -> 4.2439915824e-314   (must be 1)
//   `Array<double>.AddRange(Array<long>)`  -> 5e-324              (must be 1)
//   `Array<float>.AddRange(Array<int>)`    -> 1e-45               (must be 1)
//
// (the issue measured `5e-324` for the first row; the exact garbage is
// uninitialised-memory dependent — the invariant is "not the right number".)
//
// ALSO A MEMORY-SAFETY DEFECT, not only a wrong number. When the two strides
// differ the raw path reads the source's backing buffer past its end. Under
// ASan, over a 3-element `Array<int>` source:
//
//   ==677931==ERROR: AddressSanitizer: heap-buffer-overflow on address ...
//   READ of size 8 at 0x7b5a267e001c thread T0
//       #0 memcpy
//       #1 bz_array_add build/../src/runtime/bezel_runtime_collections.cpp:897:5
//       #2 main
//   0x7b5a267e001c is located 0 bytes after 12-byte region
//       [0x7b5a267e0010,0x7b5a267e001c)
//
// THE FIX. The element-type guard the arm's NON-array-backed source path
// already carries (the #2721 normalizer) is applied to the RAW path too, with
// the SAME diagnostic, so the two source paths agree on the same program: a
// lazy source of `int` was already rejected; an array-backed source of `int`
// now is as well. §5.1's implicit-conversion table is a table of VALUE
// conversions and holds no collection-level element-wise conversion, so
// CONVERTING the source's elements is not a remedy the spec offers — and the
// receiver's element type is the one the source's elements would have to
// become.
//
// The guard compares the LOWERED LLVM types (the LAYOUT), not type identity:
// a covariant `Array<Widget>` at an `Array<Object>` receiver is ADMITTED by
// §12.9 and both lower to a pointer, so a type-identity test would
// false-reject it.
//
// ORACLES. `runAot` / `runAotChecked` — the AOT path, never the deprecated
// in-process JIT harness. A rejection is asserted with the SHARED helpers in
// tests/support/aot_result_asserts.hpp: `failedAtCompileTimeWithRealLocation`
// (the program was REJECTED by the compiler, with a real source location —
// not a runtime crash, a timeout or an ASan report) together with
// `diagnosticMessageContains` (the diagnostic names §4.4's requirement).
// `r.ran == false` alone cannot tell a rejection from a crash
// (tests/support/aot_result_asserts.hpp's header).

#include <string>

#include "support/aot_result_asserts.hpp"   // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"           // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The diagnostic both source paths now report, as a SUBSTRING: the member
// signature plus the requirement it states.
const char kAddRangeElementTypeDiagnostic[] =
    "AddRange(items: IEnumerable<T>)' requires an enumerable source";

// A program the compiler must REJECT: the receiver's element type and the
// source's element type differ, and the source is ARRAY-BACKED.
std::string prog(const std::string& body) {
    return "module M; import System.Collections.Generic; "
           "class C public static method Main(): int " + body + " end Main; end C;";
}

// The issue's own repro: `Array<double>.AddRange(Array<int>)` — the source's
// element type is `int`, the receiver's is `double`.
const char* kIntSourceIntoDoubleReceiver =
    "  using var a: Array<int> := new Array<int>(); "
    "  a.Add(1); a.Add(2); "
    "  using var b: Array<double> := new Array<double>(); "
    "  b.AddRange(a); "
    "  Console.WriteLine(b.Count); "
    "  Console.WriteLine(b[0].ToString()); "
    "  Console.WriteLine(b[1].ToString()); "
    "  return 0; ";

// The issue's second row: `Array<double>.AddRange(Array<long>)`. Here the two
// strides COINCIDE (8 bytes each), so the copy reads in bounds — the value is
// simply the source's `long` BITS read back as a `double`.
const char* kLongSourceIntoDoubleReceiver =
    "  using var a: Array<long> := new Array<long>(); "
    "  a.Add(1L); "
    "  using var b: Array<double> := new Array<double>(); "
    "  b.AddRange(a); "
    "  Console.WriteLine(b.Count); "
    "  Console.WriteLine(b[0].ToString()); "
    "  return 0; ";

// The `float` twin: `int` (4 bytes) into a `float` element (4 bytes) — the
// strides agree too, and the int's BITS are read back as a `float`.
const char* kIntSourceIntoFloatReceiver =
    "  using var a: Array<int> := new Array<int>(); "
    "  a.Add(1); "
    "  using var b: Array<float> := new Array<float>(); "
    "  b.AddRange(a); "
    "  Console.WriteLine(b.Count); "
    "  Console.WriteLine(b[0].ToString()); "
    "  return 0; ";

// A REFERENCE element type at the receiver over a VALUE-typed source: the
// copy puts the source's int BITS into a `string` slot as a POINTER, and the
// arm's own `emitStringRetain` then retains that garbage. 200 iterations, so
// the leg is not a one-shot.
//
// ⚠ The strings here are RUNTIME-built (`$"v-{i}"`), never literals: an
// rc-sentinel literal makes the retain a no-op and the leg vacuous.
const char* kReferenceReceiverOverValueSource =
    "  var total := 0; "
    "  for var i in 1..200 do "
    "    using var a: Array<int> := new Array<int>(); "
    "    a.Add(i); "
    "    using var b: Array<string> := new Array<string>(); "
    "    b.AddRange(a); "
    "    total := total + b.Count; "
    "  end; "
    "  Console.WriteLine(total); "
    "  return 0; ";

// The SAME program shape over a LAZY source (the non-array-backed path). The
// lazy path was ALREADY rejected before this fix; the point of the row is
// that the two source paths now AGREE — the same ill-typed program, spelled
// over an array-backed source and over a lazy source, gets the same verdict.
const char* kLazySourceOfInt =
    "  using var a: Array<int> := new Array<int>(); "
    "  a.Add(1); "
    "  using var b: Array<double> := new Array<double>(); "
    "  b.AddRange(a.Where(lambda(x: int) => x > 0)); "
    "  Console.WriteLine(b.Count); "
    "  return 0; ";

// The WELL-TYPED reference-element copy — the boundary control. §4.4's
// signature is satisfied (`Array<string>` IS an `IEnumerable<string>`), so the
// copy must still happen, and its per-element +1 must still be balanced
// (§28.11: the appended slot holds a BORROWED COPY of the source's element,
// retained once and released once).
//
// 200 iterations × 3 elements of len($"v-{i}"): 9×3 + 90×4 + 101×5 = 892 per
// element, × 3 elements = 2676.
//
// The string is a borrowed PARAMETER, so the pre-existing #422 local-escape
// leak is not what is being measured.
const char* kWellTypedStringCopyDriver =
    "module M; import System.Collections.Generic; "
    "class C "
    "  public static method Build(s: string): int "
    "    using var a: Array<string> := new Array<string>(); "
    "    a.Add(s); a.Add(s); a.Add(s); "
    "    using var b: Array<string> := new Array<string>(); "
    "    b.AddRange(a); "
    "    return b[0].Length + b[1].Length + b[2].Length; "
    "  end Build; "
    "  public static method Main(): int "
    "    var total := 0; "
    "    for var i in 1..200 do "
    "      total := total + C.Build($\"v-{i}\"); "
    "    end; "
    "    Console.WriteLine(total); "
    "    return 42; "
    "  end Main; "
    "end C;";

}  // namespace

// ═══════════════════════════════════════════════════════════════════════════
// (A) THE ISSUE'S REPRO. `Array<double>.AddRange(Array<int>)` is rejected
// with §4.4's diagnostic. Pre-fix it was ADMITTED and printed `1`/`2` as the
// int's BITS decoded as a double (4.2439915824e-314 / 0).
// ═══════════════════════════════════════════════════════════════════════════
BEZEL_TEST(array_addrange_element_type_10578,
           int_source_into_double_receiver_is_rejected_stdlib_4_4) {
    JitResult r = runAot(prog(kIntSourceIntoDoubleReceiver));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, kAddRangeElementTypeDiagnostic));
}

// ═══════════════════════════════════════════════════════════════════════════
// (B) The issue's second row: `Array<double>.AddRange(Array<long>)`.
// ═══════════════════════════════════════════════════════════════════════════
BEZEL_TEST(array_addrange_element_type_10578,
           long_source_into_double_receiver_is_rejected_stdlib_4_4) {
    JitResult r = runAot(prog(kLongSourceIntoDoubleReceiver));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, kAddRangeElementTypeDiagnostic));
}

// ═══════════════════════════════════════════════════════════════════════════
// (C) The `float` twin: the same shape one element type over.
// ═══════════════════════════════════════════════════════════════════════════
BEZEL_TEST(array_addrange_element_type_10578,
           int_source_into_float_receiver_is_rejected_stdlib_4_4) {
    JitResult r = runAot(prog(kIntSourceIntoFloatReceiver));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, kAddRangeElementTypeDiagnostic));
}

// ═══════════════════════════════════════════════════════════════════════════
// (D) THE MEMORY-SAFETY LEG — a REFERENCE element type at the receiver over a
// VALUE-typed source, 200 times, under ASan/LSan.
//
// Pre-fix the copy puts the source's int BITS into a `string` slot as a
// POINTER and the arm's own `emitStringRetain` then retains that garbage
// pointer, so the program dies inside the runtime (a SEGV on a wild address,
// an ASan report under this oracle) and NO §4.4 diagnostic is produced. The
// row therefore pins the REJECTION, which is also what makes the program
// memory-safe.
//
// ⚠ No skip-absorbing guard: `failedAtCompileTimeWithRealLocation` already
// excludes an ASan report, a crash and a timeout, so a toolchain that cannot
// link ASan makes this row RED rather than silently green.
// ═══════════════════════════════════════════════════════════════════════════
BEZEL_TEST(array_addrange_element_type_10578,
           reference_receiver_over_value_source_is_memory_safe_stdlib_4_4) {
    JitResult r = runAotChecked(prog(kReferenceReceiverOverValueSource));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(r, kAddRangeElementTypeDiagnostic));
}

// ═══════════════════════════════════════════════════════════════════════════
// (E) THE TWO SOURCE PATHS AGREE. The same ill-typed program over a LAZY
// source was ALREADY rejected before this fix; the array-backed spelling must
// get the same verdict and the same diagnostic.
//
// Pre-fix the array-backed half had NO diagnostic, so the row is RED on the
// base.
// ═══════════════════════════════════════════════════════════════════════════
BEZEL_TEST(array_addrange_element_type_10578,
           array_backed_and_lazy_sources_agree_stdlib_4_4) {
    JitResult lazy = runAot(prog(kLazySourceOfInt));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(lazy));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(lazy, kAddRangeElementTypeDiagnostic));

    JitResult arrayBacked = runAot(prog(kIntSourceIntoDoubleReceiver));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(arrayBacked));
    BEZEL_EXPECT_TRUE(
        diagnosticMessageContains(arrayBacked, kAddRangeElementTypeDiagnostic));
}

// ═══════════════════════════════════════════════════════════════════════════
// (F) THE BOUNDARY CONTROL — the WELL-TYPED copy still happens, and its
// per-element reference balance survives the fix. A corpus case cannot
// express "LeakSanitizer-clean over 200 iterations", so this is one of the
// suite's two gtest boundary controls.
//
// It is GREEN on the base (it pins the behaviour that must NOT change) and is
// RED under a plausible wrong fix: one that rejects EVERY `AddRange` (the
// diagnostic would fire on a well-typed source), one that drops the
// per-element retain (LSan fires), or one that retains twice (LSan fires).
//
// 200 iterations × 3 elements of len($"v-{i}"): 9×3 + 90×4 + 101×5 = 892 per
// element, × 3 elements = 2676.
// ═══════════════════════════════════════════════════════════════════════════
BEZEL_TEST(array_addrange_element_type_10578,
           well_typed_string_copy_is_leak_clean_stdlib_4_4) {
    JitResult r = runAotChecked(kWellTypedStringCopyDriver);
    BEZEL_EXPECT_TRUE(r.ran);          // no leak AND no double-free
    BEZEL_EXPECT_EQ(r.exitCode, 42);
    BEZEL_EXPECT_EQ(r.stdoutText, "2676\n");
}
