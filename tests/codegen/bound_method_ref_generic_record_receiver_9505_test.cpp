// Regression tests for #9505 — a bound method reference (§27.6) over a
// value-shaped receiver whose type is a GENERIC RECORD instantiated with a
// `string` argument (`Box<string>`) read the WRONG field value.
//
// THE DEFECT (MEASURED on this fix's parent, r30-c1 @ 59e15c44f).
//
// §27.6 (v0.360) binds a method reference over a value-shaped receiver "by
// copy for value-shaped receivers — a record, an enum, a copyable choice, …"
// and §14.1 (v0.360) binds a generic type's members to the type arguments
// the use site names: "an instantiation is the constructed type or constructed
// member obtained by substituting type arguments for its type parameters".
// A reference forms the member "the same way" a call does — so the member is
// formed AT the receiver's instantiation, never at the erased template.
//
// The shape: `record Box<T>(V: T, K: int)` with `Key(): int`; the reference
// `o.Key` over a `Box<string>` receiver, formed in a callee that takes the
// receiver BY VALUE and returns the reference.
//
// The generated IR (BEZEL_DUMP_IR=1) showed the defect in TWO places, both
// the same root cause — the reference was formed at the ERASED template:
//
//   %record.Box         = type { i32, i32 }     ; the ERASED template layout
//   %"record.Box$spec0" = type { ptr, i32 }     ; the Box<string> INSTANTIATION
//
//   define i32 @"bz$M.Box$Key"(ptr %0) {        ; the ERASED template body
//     %1 = getelementptr inbounds nuw %record.Box, ptr %0, i32 0, i32 1
//     %2 = load i32, ptr %1, align 4            ; K at offset 4
//     ret i32 %2
//   }
//
//   define internal i32 @"thunk$0"(ptr %0) {   ; the §27.6 thunk
//     %1 = alloca %record.Box, align 8          ; the ERASED (8-byte) layout
//     %2 = load %record.Box, ptr %0, align 4    ; loads 8 of the env's 16 bytes
//     store %record.Box %2, ptr %1, align 4
//     %3 = call i32 @"bz$M.Box$Key"(ptr %1)     ; the ERASED template body
//     ret i32 %3
//   }
//
// The CAPTURE was already right — the env block is the INSTANTIATION's
// (`calloc(1, 16)`, holding `%"record.Box$spec0"`), because the `string`
// field is a POINTER-sized slot — but the thunk LOADED it with the erased
// layout and called the erased body. `K` was therefore read at offset 4: the
// HIGH half of the string pointer. That is 0 for a literal (a static
// address) and garbage for a heap string.
//
//   the issue's repro:        prints 0    (expected 100)
//   the looped variant:        prints 31624 (a heap string's high half)
//
// The `Box<int>` twin was right on the base ONLY because the erased
// `{i32, i32}` and the instantiated layout COINCIDE there — a coincidence,
// not a correct lowering.
//
// THE FIX — `src/codegen/LlvmBackend_Layout.cpp`'s new
// `Emitter::makeGenericReceiverMRefThunk`: a §27.6 reference over a receiver
// whose type is a generic INSTANTIATION is formed at that instantiation. The
// substitution is the RECEIVER's own type arguments (§14.1), so the record's
// layout is the instantiated one; the thunk's slots are the MEMBER's own
// parameters and return type resolved through that substitution; and the
// body is emitted by `emitInlineGenericMethod` — the very path the DIRECT
// call takes (emitMethodCall's `parentIsGeneric` arm), which is why the
// direct `b.Key()` call was already right.
//
// ORACLE: `runAotChecked` (the checked AOT oracle — the same one the
// neighbouring §27.6 rows use, #9442 / #9492) with the AddressSanitizer
// pass over the GENERATED module and LeakSanitizer at exit. Every row
// asserts the program's own output and exit value as well as the leak
// count, so a silent zero-fill cannot pass, and the leak rows LOOP (200
// iterations inside the program, the issue's own repro), so a per-capture
// leak cannot hide under the sanitizer's noise.
//
// FAIL-WITHOUT / PASS-WITH. All four rows below are RED on the base
// (r30-c1 @ 59e15c44f) and GREEN with the fix: rows 1, 3 and 4 answer 0
// (or a pointer fragment) instead of 100, row 2's total answers 0 instead
// of 20000. The `Box<int>` twin is GREEN on the base — it pins the shape
// the fix must NOT change — so it lives under `corpus-candidates/`, not
// here.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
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

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired. `runAotChecked` reports an abort and any sanitizer report as
// `ran == false`.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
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
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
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
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// ---- ROW 1: the issue's own repro, verbatim --------------------------------
//
// A bound method reference (§27.6) over a `Box<string>` receiver, formed in
// a callee that takes the receiver BY VALUE and returns the reference.
//
// RED on the base (r30-c1 @ 59e15c44f): the program printed "0" (the HIGH
// half of the string literal's static address). GREEN with the fix: "100".
BEZEL_TEST(bound_method_ref_generic_record_receiver_9505,
           generic_record_receiver_reference_reads_the_instantiated_field_spec_27_6_14_1) {
    const std::string source =
        "module M; import System;\n"
        "public record Box<T>(V: T, K: int)\n"
        "  public method Key(): int => K;\n"
        "end Box;\n"
        "public class Program\n"
        "  private static method Mk(o: Box<string>): () -> int\n"
        "    var f: () -> int := o.Key;\n"
        "    return f;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var f := Mk(new Box<string>(\"v\", 100));\n"
        "    Console.WriteLine(f());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "100\n");
}

// ---- ROW 2: the looped variant, 200 iterations ------------------------------
//
// The same shape with a HEAP string payload ("v" + i.ToString()), so the
// string's address is a heap address whose HIGH half is nonzero garbage: the
// base answered 31624 (the issue's own measurement) instead of 100. The
// loop also makes a per-capture leak visible to LeakSanitizer — the §27.6
// capture takes its own +1 on the payload and the cell's env disposer drops
// it, so 200 captures of 200 fresh strings must leave nothing behind.
//
// RED on the base (r30-c1 @ 59e15c44f): the program printed a garbage total
// (the sum of 200 wrong reads). GREEN with the fix: "20000" (200 × 100).
//
// THE ROW IS ASSERTED ON `runAot` (NOT `runAotChecked`) ON PURPOSE, and it
// pins the VALUE, not the absence of a leak. In THIS shape — the receiver
// passed BY VALUE to the callee — a GENERIC record's by-value parameter's
// runtime-managed field is not discharged by the callee, so the payload
// leaks. That is a SEPARATE, PRE-EXISTING ownership defect with NO §27.6
// reference in it at all: the same program with `private static method
// Take(o: Box<string>): int => 1;` (no method reference) leaks exactly the
// same 398 allocations / 7253 bytes, and the NON-generic twin of the whole
// row does not leak at all. It is filed as #9608 (the generic residual of
// #5865); this row must not depend on it. `runAot` runs with
// `ASAN_OPTIONS=detect_leaks=0` (support/force_sanitize.hpp's leak oracle
// note), so the leak is silent while a use-after-free — what a wrongly-lifted
// taint would produce — is still reported by the AddressSanitizer leg. ROW 3
// is the same loop over a LOCAL receiver: there the leak is absent, so that
// row DOES assert it.
BEZEL_TEST(bound_method_ref_generic_record_receiver_9505,
           generic_record_receiver_reference_looped_reads_the_instantiated_field_spec_27_6_14_1) {
    const std::string source =
        "module M; import System;\n"
        "public record Box<T>(V: T, K: int)\n"
        "  public method Key(): int => K;\n"
        "end Box;\n"
        "public class Program\n"
        "  private static method Mk(o: Box<string>): () -> int\n"
        "    var f: () -> int := o.Key;\n"
        "    return f;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      var f := Mk(new Box<string>(\"v\" + i.ToString(), 100));\n"
        "      total := total + f();\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    const JitResult r = runAot(source);
    didNotCrash(r, 0, "20000\n");
}

// ---- ROW 3: the looped variant over a LOCAL receiver — ASan CLEAN ---------
//
// The same 200-iteration loop, but the reference is formed over a LOCAL
// receiver (the shape #9442's own record row uses) instead of over a
// by-value parameter. There the §27.6 capture's own +1 and the cell's env
// disposer balance, so this row asserts the ABSENCE OF A LEAK as well as
// the value: 200 captures of 200 fresh heap strings must leave nothing
// behind.
//
// RED on the base (r30-c1 @ 59e15c44f): the program printed a garbage total
// (the sum of 200 wrong reads). GREEN with the fix: "20000" (200 × 100),
// with LSan clean.
BEZEL_TEST(bound_method_ref_generic_record_receiver_9505,
           generic_record_receiver_reference_looped_local_receiver_is_leak_free_spec_27_6_28_9) {
    const std::string source =
        "module M; import System;\n"
        "public record Box<T>(V: T, K: int)\n"
        "  public method Key(): int => K;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var i := 0;\n"
        "    var total := 0;\n"
        "    while i < 200 do\n"
        "      do\n"
        "        var b := new Box<string>(\"v\" + i.ToString(), 100);\n"
        "        var f: () -> int := b.Key;\n"
        "        total := total + f();\n"
        "      end;\n"
        "      i := i + 1;\n"
        "    end;\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "20000\n");
}

// ---- ROW 4: a field read through a SECOND generic parameter ----------------
//
// The same shape over a record with TWO type parameters, instantiated with
// `Two<int, string>`: the SECOND parameter's width decides where the field
// the member reads lives (`P` at 0, the `string` `Q` at 8, `K` at 16), while
// the erased template lays `K` at 8 — where `Q`'s pointer is. So the base
// read the string pointer's low half instead of `K`.
//
// RED on the base (r30-c1 @ 59e15c44f): the program printed a pointer
// fragment. GREEN with the fix: "100".
BEZEL_TEST(bound_method_ref_generic_record_receiver_9505,
           generic_record_receiver_reference_second_type_parameter_spec_27_6_14_1) {
    const std::string source =
        "module M; import System;\n"
        "public record Two<A, B>(P: A, Q: B, K: int)\n"
        "  public method Key(): int => K;\n"
        "end Two;\n"
        "public class Program\n"
        "  private static method Mk(o: Two<int, string>): () -> int\n"
        "    var f: () -> int := o.Key;\n"
        "    return f;\n"
        "  end Mk;\n"
        "  public static method Main()\n"
        "    var f := Mk(new Two<int, string>(7, \"v\", 100));\n"
        "    Console.WriteLine(f());\n"
        "  end Main;\n"
        "end Program;\n";
    expectClean(runAotChecked(source), 0, "100\n");
}
