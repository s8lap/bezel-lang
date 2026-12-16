// Codegen — #10748 / §7.7, §15.4, §28.3, §28.9, §28.11 (v0.361).
//
// THE DEFECT. `null ?? [1, 2, 3]` — a collection literal on the RIGHT arm of
// a DEGENERATE `??` — materializes an EMPTY array: the literal never lowers,
// the join degrades to a null behind codegen's #2434 note, and the enclosing
// local keeps a ZERO-initialized value, so `b.Count` reads 0 where the three
// elements require 3.
//
// §7.7 (v0.361): "`a ?? b` returns `a` if non-null, else `b`" — and a
// DEGENERATE join (a statically-null left arm) has exactly one reachable arm,
// so its result IS the right operand's value. §15.4: "A collection literal has
// no standalone type. It is well-typed only in a context that provides the
// target type: a type annotation, or the parameter type of a method call" —
// so the target type comes from the enclosing target-typed position (here: a
// local declaration's annotation).
//
// MECHANISM (MEASURED with a temporary debug print in `lowerCoalesce`,
// src/codegen/LlvmBackend_Exprs2.cpp). In the degenerate arm the target type
// was read from the JOIN's own type and then from the LEFT operand's type.
// MEASURED: the join's type is NULL (the sema's "LHS untyped or null literal
// — fall back to the RHS type" leaves it unset, because the RIGHT operand —
// the collection literal — has no type of its own, §15.4), and the left
// operand's type is the null literal's polymorphic-null type (`Object?`),
// which no collection materializer accepts. So the literal did not lower at
// all.
//
// THE FIX, in the codegen, in two halves:
//   * the degenerate arm reads the RIGHT operand's own type — the channel
//     §15.4 already uses for a lambda's collection-literal body;
//   * the target-typed position (a local declaration's annotation) SUPPLIES
//     that type onto the literal, so the shared "materialize this literal
//     against this target type" helper builds the SAME collection the
//     direct-literal initializer builds;
//   * the disposal eligibility sees through the degenerate `??` too, so the
//     literal's backing is reclaimed at scope end exactly as it is for a
//     direct literal (§28.9 / §28.11 — "reclaimed with the instance").
//
// MEASURED pre-fix (r30-c1 @ c0a573996), `bezelc` on the issue's literal
// repro: the program printed "0" and exited 0, with the note "internal:
// lowerLocalDecl's initializer expression failed to lower to a value for
// this local's slot (degraded to a zero-initialized value) — #2434".
//
// ORACLE. `runAot` (the strict AOT path — fork-isolated Driver::compileFile +
// clang link + native exec; never the deprecated in-process JIT harness). 200
// iterations, exact stdout, exact exit code, and the ASan / LeakSanitizer
// legs (`assertNoLeak`).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited with the program's own
// exit code, it printed EXACTLY the expected output, and neither
// AddressSanitizer nor the runtime's §28.9 over-release check fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, int exitCode, const std::string& out) {
    didNotCrash(r, exitCode, out);
    assertNoLeak(r);
}

}  // namespace

// The issue's repro, verbatim: `null ?? [1, 2, 3]` at a local declaration
// annotated `Array<int>`. §15.4: the annotation supplies the literal's
// target type; §7.7: the degenerate join's result is the right operand's
// value.
//
// MEASURED pre-fix (r30-c1 @ c0a573996): printed "0", exit 0, with the
// #2434 "initializer expression failed to lower to a value" note.
BEZEL_TEST(coalesce_null_literal_collection_literal_10748,
           coalesce_null_literal_left_arm_collection_literal_spec_7_7) {
    JitResult r = runAot(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    for var i in 0..<200 do "
        "      var b: Array<int> := null ?? [1, 2, 3]; "
        "      if i = 199 then "
        "        Console.WriteLine(b.Count); "
        "      end if; "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectClean(r, 0, "3\n");
}

// The SAME shape at a `Array<string>` target: the literal's element type
// comes from the annotation, so the elements are checked and materialized as
// strings (§15.4) — and the string elements' +1 is released at scope end
// (§28.9 / §28.11).
//
// MEASURED pre-fix (r30-c1 @ c0a573996): printed "0", exit 0, with the
// #2434 note.
BEZEL_TEST(coalesce_null_literal_collection_literal_10748,
           coalesce_null_literal_left_arm_string_element_spec_15_4) {
    JitResult r = runAot(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    for var i in 0..<200 do "
        "      var b: Array<string> := null ?? [\"a\", \"bb\"]; "
        "      if i = 199 then "
        "        Console.WriteLine(b.Count); "
        "      end if; "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectClean(r, 0, "2\n");
}

// The NESTED shape: a degenerate join whose right operand is ANOTHER
// degenerate join — `null ?? (null ?? [1, 2, 3])`. §7.7's "the result type is
// the right operand's type" carries the CONTEXT's target type down the chain
// to the literal at its end, so the inner join materializes the literal
// against the local's annotation.
//
// MEASURED pre-fix (r30-c1 @ c0a573996): printed "0", exit 0, with the
// #2434 note.
BEZEL_TEST(coalesce_null_literal_collection_literal_10748,
           coalesce_nested_null_literal_left_arm_collection_literal_spec_7_7) {
    JitResult r = runAot(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    for var i in 0..<200 do "
        "      var b: Array<int> := null ?? (null ?? [1, 2, 3]); "
        "      if i = 199 then "
        "        Console.WriteLine(b.Count); "
        "      end if; "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    expectClean(r, 0, "3\n");
}

// The LIST target. §15.4's target list names `LinkedList<T>` (the borrowing
// family); this revision has NO `List<T>` type name (the compiler reports
// "unresolved type name 'List'"), and `IList<T>` is an INTERFACE — not on
// §15.4's closed target list, which admits only concrete collections.
//
// NO LEAK ASSERTION on this row, and the reason is a PRE-EXISTING defect
// this fix does not touch: a `LinkedList<T>` LITERAL's backing is not
// reclaimed at scope end (issue #7738) — the DIRECT-literal twin
// (`var l: LinkedList<int> := [1, 2, 3];`) leaks identically (MEASURED:
// 21492 bytes in 597 allocations over 200 iterations, the same
// `llist_node_alloc` frames). The leak is the family's, not this row's.
//
// MEASURED pre-fix (r30-c1 @ c0a573996): printed "0", exit 0, with the
// #2434 note.
BEZEL_TEST(coalesce_null_literal_collection_literal_10748,
           coalesce_null_literal_left_arm_linked_list_target_spec_15_4) {
    JitResult r = runAot(
        "module M; "
        "public class Program "
        "  public static method Main(): int "
        "    for var i in 0..<200 do "
        "      var b: LinkedList<int> := null ?? [1, 2, 3]; "
        "      if i = 199 then "
        "        Console.WriteLine(b.Count); "
        "      end if; "
        "    end for; "
        "    return 0; "
        "  end Main; "
        "end Program;");
    didNotCrash(r, 0, "3\n");
}
