// fix #8679 (spec §7.5, stdlib §4.1–§4.3, v0.360): the `?.` spelling of a
// MUTATING member of a POLYMORPHIC collection interface must report the #853
// fence EXACTLY ONCE — the same single diagnostic the `.` spelling gets.
//
// THE RULES.
//   §7.5 (docs/Bezel_Language_Spec.md, v0.360) "`x?.M` returns null if `x` is
//   null; otherwise it performs the access. The result type is always
//   nullable." The `?.` spelling resolves the member exactly as the `.`
//   spelling does — so the two spellings of ONE member may not disagree, and
//   ONE source error is ONE diagnostic.
//   stdlib §4.1 (v0.360) `ICollection<T>` declares `Add(item: T)` /
//   `Clear()` / `Contains(item: T): bool` / `Remove(item: T): bool`;
//   stdlib §4.2 (v0.360) the owning pair `IOwningCollection<T>` /
//   `IOwningList<T>` declares the same mutators (`Insert` on the owning LIST).
//   The `.` spelling of those members is REFUSED by codegen's #853 fence:
//   those interfaces are implemented by collections with incompatible runtime
//   representations (array / linked-list / hash-table), the concrete backing
//   is erased at the interface, and no single runtime dispatch is sound.
//
// THE DEFECT (issue #8679, MEASURED by its reporter on the tip).
//   `c?.Add(4)` / `c?.Clear()` on an `ICollection<int>?` receiver printed the
//   fence diagnostic TWICE — the same text, at the same line:col:
//
//     fence_icol_add.bzl:6:5: `.Add` through a polymorphic collection
//     interface (IReadOnlyCollection<T> / ICollection<T> / IOwningCollection<T>
//     / IOwningList<T>) is not yet supported in codegen (stdlib §4.1–§4.3,
//     #853): ...
//     fence_icol_add.bzl:6:5: `.Add` through a polymorphic collection
//     interface (IReadOnlyCollection<T> / ICollection<T> / IOwningCollection<T>
//     / IOwningList<T>) is not yet supported in codegen (stdlib §4.1–§4.3,
//     #853): ...
//
//   The `.` spelling and `c?.Remove(8)` printed it ONCE. The program stayed
//   REFUSED on both arms (no binary, rc != 0) — only the DUPLICATE is the
//   defect.
//
// WHY THE DUPLICATE (the root cause, in codegen).
//   Two routes lower the SAME synthetic `.` call of the `?.` member, and both
//   reach the ONE fence in `tryLowerCollectionInstanceCall`:
//     * `lowerNullCondBuiltinCall` (#8501, 5bfbe3d4f) lowers the `.` twin
//       SPECULATIVALLY; the fence reports the diagnostic and returns a POISON
//       value, and a twin that produced a value keeps its diagnostic (the
//       speculative rollback only fires for a twin that produced NOTHING).
//       The UNIT result then yields no value to lift, so the function returns
//       nullptr — which its caller cannot tell from "the twin declined";
//     * `lowerNullCondCall`'s #8583 (7425062ee) fallback arm — which exists
//       for exactly these members — then lowers the SAME `.` call a second
//       time and the fence reports the SAME refusal AGAIN.
//   `Remove` was spared because it returns `bool`, so sema types the `?.`
//       access `bool?` (#8583's sema arm): the twin path returns the lifted
//       value, the caller returns early, and the fallback never runs.
//
// THE ROWS BELOW.
//   Each row is RED on the base (the fence is reported TWICE) and GREEN with
//   the fix (the fence is reported ONCE, and the refusal is kept).
//   The rows count the fence's OCCURRENCES in the compiler's own output — the
//   count, not the presence: a diagnostic-count assertion is the only oracle
//   that can see a duplicate report.
//
//   THE LEAK DIMENSION is vacuous here and is NOT asserted: the program is
//   REFUSED, so it never runs and never allocates (§7.5's short-circuit is
//   not even reached — the compile fails first). The memory net over the
//   RUNNING neighbour of this path (a unit `?.` call over a non-null concrete
//   collection) is the existing #8501 row
//   `null_cond_direct_void_builtin_8501.mutating_nullcond_procedure_is_memory_clean_7_5`,
//   which this fix must keep green.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The #853 fence's wording, as the `.` spelling emits it. The `?.` spelling
// reaches the SAME fence, so the needle is the same string — only the member
// name differs.
std::string fenceNeedle(const char* member) {
    return std::string("`.") + member +
           "` through a polymorphic collection interface";
}

// The issue's own repro, VERBATIM (issue #8679's probe
// `probes8679/fence_icol_add.bzl`): a collection-interface view over an
// Array, and the `?.` spelling of the mutator.
constexpr const char* kIssueReproAdd = R"bzl(
module Conf;
public class Program
  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var c: ICollection<int>? := a;
    c?.Add(4);
    Console.WriteLine(a.Count);
  end Main;
end Program;
)bzl";

// The issue's `c?.Clear()` twin, VERBATIM (issue #8679's probe
// `probes8679/fence_icol_clear.bzl`).
constexpr const char* kIssueReproClear = R"bzl(
module Conf;
public class Program
  public static method Main()
    var a: Array<int> := [7, 8, 9];
    var c: ICollection<int>? := a;
    c?.Clear();
    Console.WriteLine(a.Count);
  end Main;
end Program;
)bzl";

// The refusal is KEPT and the fence is reported EXACTLY ONCE.
//
//   * `!r.ran` — the program is REFUSED: it never ran (no binary, and the
//     compiler's exit code is non-zero — the issue's "the program must stay
//     REFUSED (rc != 0, no binary)"). A `runAot` rejection leaves `ran` false
//     and `exitCode` at its default, because no program exit status exists.
//   * `stdoutText` empty — nothing ran, so nothing was printed.
//   * `failedAtCompileTimeWithRealLocation` — the refusal is the COMPILER's
//     own diagnostic at a real source location, not a crash, a hang or an
//     ASan report (the four outcomes `!r.ran` alone cannot tell apart).
//   * the fence's OCCURRENCE COUNT is exactly 1 — the duplicate is gone.
void expectRefusedOnce(const std::string& program, const char* member) {
    JitResult r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.stdoutText.empty());
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_EQ(
        bezel::test::diagnosticMessageCount(r, fenceNeedle(member).c_str()), 1);
}

}  // namespace

// stdlib §4.1 / §7.5: `ICollection<int>?.Add(4)` is REFUSED — exactly as the
// `.` spelling `ICollection<int>.Add(4)` is (#853: the concrete backing is
// erased at the interface) — and the refusal is reported ONCE.
//
// Before the fix the fence diagnostic appeared TWICE (same text, same
// line:col); the row counts the occurrences, so it is RED on that base.
BEZEL_TEST(null_cond_collection_iface_fence_once_8679,
           icol_add_fence_reported_once_spec_7_5) {
    expectRefusedOnce(kIssueReproAdd, "Add");
}

// stdlib §4.1 / §7.5: the `c?.Clear()` twin — the same single diagnostic.
BEZEL_TEST(null_cond_collection_iface_fence_once_8679,
           icol_clear_fence_reported_once_spec_7_5) {
    expectRefusedOnce(kIssueReproClear, "Clear");
}

// The issue's repro, compiled 200 times in a row.
//
// The verdict of a REFUSED program is a per-compilation fact: the fence is
// reported once per compilation, at the same location, with the same text —
// never twice (the duplicate) and never zero times (a vanished refusal). The
// loop also pins that the refusal does not depend on how many compilations
// the process has already done (the `?.` lowering parks a synthetic call for
// the compilation's lifetime, and the speculative twin's diagnostics are
// rolled back per compilation).
//
// It is RED on the base: EVERY iteration of the base reports the fence twice.
BEZEL_TEST(null_cond_collection_iface_fence_once_8679,
           issue_repro_fence_reported_once_over_200_compiles_spec_7_5) {
    const std::string needle = fenceNeedle("Add");
    for (int i = 0; i < 200; ++i) {
        JitResult r = runAot(kIssueReproAdd);
        const int occurrences =
            bezel::test::diagnosticMessageCount(r, needle.c_str());
        if (!r.ran && r.stdoutText.empty() && occurrences == 1) continue;
        // Report the first iteration that is not the expected verdict, with
        // the numbers, and stop: the loop's value is the verdict's
        // STABILITY, not a count of failures.
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(r.stdoutText.empty());
        BEZEL_EXPECT_EQ(occurrences, 1);
        return;
    }
}
