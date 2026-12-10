// Sema — #10530 / stdlib §6.1 (`CancellationTokenSource`), §8.1
// (`Stopwatch`), §6.10 (`TaskScope`) + language spec §26.5 rule 2, §27.6,
// §8.1 (v0.361).
//
// THE DEFECT. A BARE (non-call) member reference over a DECLARATION-LESS
// built-in receiver whose head is on NO closed-surface table was ACCEPTED:
//
//     using var c: CancellationTokenSource := new CancellationTokenSource();
//     var f: () -> int := c.Xyz;     // compiled; `f` zero-initialized (#2434)
//     Console.WriteLine(f().ToString());   // SEGV (exit 139)
//
// The access was left UNRESOLVED — a declaration-less built-in has no
// `TypeDecl`, so the ordinary member lookup asks a member table that does not
// exist and finds nothing — and nothing turned that into a diagnostic: the
// refusal that does (`builtinClosedRecordMemberReason`) is keyed on a
// WHITELIST of seven head names (`DateTime`, `TimeSpan`, `DateOnly`,
// `TimeOnly`, `Guid`, `Random`, `StringBuilder`), so every OTHER built-in
// head BYPASSED it. The CONTROL on `Random` (which HAS a closed-surface table)
// was refused at compile time all along.
//
// THE RULE. §26.5 rule 2 (v0.361): "Where neither rule 1 nor this search
// supplies the name, nothing supplies it: the access names no member and is a
// compile error at the name, the diagnostic naming the receiver's static
// type." §27.6: a receiver-qualified method reference resolves "the member
// resolved on the value exactly as the call `v.Scaled()` is", so the same
// no-member outcome governs the bare form.
//
// THE FIX. The refusal now reaches EVERY declaration-less built-in receiver:
// the compiler's own surface tables (the value records', the declaration-less
// built-ins', the collection families' and the stdlib's declared properties)
// are read through ONE predicate, and a name none of them declares — and no
// §26.5 extension block supplies — is a compile error naming the receiver's
// static type.
//
// ORACLE. `runAot`. The reject rows assert the SPECIFIC diagnostic text and
// that the program did NOT run, so an unrelated compile error cannot pass and
// the base's silent acceptance (which SEGFAULTS) cannot pass either.
//
// There is NO control row here: a control that admits a DECLARED member is
// green on the base arm as well as on the tip, so it pins nothing for THIS
// fix (lane contract §7 / §19a) and belongs in the conformance corpus. It is
// filed with this fix's probe set, as a corpus candidate — see the ADMITTING
// TWIN at the foot of this file.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::diagnosticMessageContains;
using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// Assert the program is REJECTED at compile time with `needle` in the message.
// `!r.ran` alone would pass on any compile error at all.
void expectRejected(const std::string& prog, const std::string& needle) {
    JitResult r = runAot(prog);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, needle.c_str()));
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, "compiler CRASHED"));
}

// A `Main` over the receiver under test, so each row differs only in the one
// reference under test.
std::string mainWith(const std::string& locals, const std::string& stmts) {
    return "module M10530; public class C public static method Main(): int " +
           locals + stmts + "return 0; end Main; end C;";
}

}  // namespace

// ===========================================================================
// THE REJECTIONS — a bare member reference to a name the receiver's
// declaration-less built-in type does not declare.
// ===========================================================================

// ROW 1 — the issue's own repro, verbatim: the bare reference over a
// `CancellationTokenSource` receiver.
//
// Pre-fix:  ACCEPTED and degraded — `f` was zero-initialized behind #2434's
//            warning and the call SEGFAULTED (exit 139).
// Post-fix: REJECTED with the unknown-member diagnostic.
BEZEL_TEST(builtin_decl_less_member_ref_10530,
           cts_bare_xyz_member_ref_is_rejected_spec_26_5_rule_2) {
    expectRejected(
        mainWith("using var c: CancellationTokenSource := new CancellationTokenSource(); ",
                 "var f: () -> int := c.Xyz; Console.WriteLine(f().ToString()); "),
        "no member `Xyz` on built-in type `CancellationTokenSource`");
}

// ROW 2 — the same rule on ANOTHER declaration-less built-in head that the
// whitelist bypassed: `Stopwatch` (stdlib §8.1).
//
// Pre-fix:  ACCEPTED and degraded to a zero-initialized slot.
// Post-fix: REJECTED.
BEZEL_TEST(builtin_decl_less_member_ref_10530,
           stopwatch_bare_xyz_member_ref_is_rejected_spec_26_5_rule_2) {
    expectRejected(
        "module M10530; import System.Diagnostics; public class C "
        "public static method Main(): int "
        "var s: Stopwatch := new Stopwatch(); "
        "var f: () -> int := s.Xyz; Console.WriteLine(f().ToString()); "
        "return 0; end Main; end C;",
        "no member `Xyz` on built-in type `Stopwatch`");
}

// ROW 3 — a THIRD head, `TaskScope` (stdlib §6.10): the refusal is a rule
// about the RECEIVER SHAPE, not about one type.
//
// Pre-fix:  ACCEPTED and degraded.
// Post-fix: REJECTED.
BEZEL_TEST(builtin_decl_less_member_ref_10530,
           task_scope_bare_xyz_member_ref_is_rejected_spec_26_5_rule_2) {
    expectRejected(
        mainWith("var ts: TaskScope := new TaskScope(); ",
                 "var f: () -> int := ts.Xyz; Console.WriteLine(f().ToString()); "),
        "no member `Xyz` on built-in type `TaskScope`");
}

// ROW 4 — the `?.` SPELLING of the same access (§7.5): the two spellings of
// ONE member must agree about whether the member EXISTS.
//
// Pre-fix:  ACCEPTED and degraded.
// Post-fix: REJECTED with the same diagnostic.
BEZEL_TEST(builtin_decl_less_member_ref_10530,
           cts_null_conditional_xyz_member_ref_is_rejected_spec_7_5) {
    expectRejected(
        mainWith("using var c: CancellationTokenSource := new CancellationTokenSource(); ",
                 "var f: () -> int := c?.Xyz; Console.WriteLine(f().ToString()); "),
        "no member `Xyz` on built-in type `CancellationTokenSource`");
}

// ROW 5 — ONE DIAGNOSTIC AT ONE SITE: the call layer's own richer refusal
// stands ALONE (§26.5 rule 2, v0.361).
//
// The call layer answers a member of a declaration-less built-in with a
// RICHER diagnostic for the heads whose instance members it enumerates —
// "no member `M` on `TaskScope`; documented surface: ..." (§6.10) — and it
// draws it from `typeCall`, i.e. AFTER the member access was visited. Asking
// this file's refusal at the member-access site therefore drew BOTH, at one
// site, for one program; the refusal now DEFERS to the call layer, which
// asks it LAST, so the richer diagnostic stands alone.
//
// The oracle is the COUNT: `diagnosticMessageCount` counts occurrences
// across the driver's whole captured stderr (a reject packs every line into
// one diagnostic), so it distinguishes "reported once" from "reported twice"
// — the shape `diagnosticMessageContains` cannot see.
//
// Pre-fix:  TWO diagnostics at the site (the generic one and the richer one).
// Post-fix: ONE — the richer one.
BEZEL_TEST(builtin_decl_less_member_ref_10530,
           one_diagnostic_at_a_call_site_spec_26_5_rule_2) {
    JitResult r = runAot(
        mainWith("var ts: TaskScope := new TaskScope(); ",
                 "ts.DisposeAsync(); "));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    // The call layer's own refusal, still drawn.
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no member `DisposeAsync` on `TaskScope`; documented surface:"));
    // ... and it is the ONLY one at the site: the generic refusal is not
    // drawn beside it.
    BEZEL_EXPECT_EQ(diagnosticMessageCount(r, "no member `DisposeAsync`"), 1);
    BEZEL_EXPECT_EQ(
        diagnosticMessageCount(r, "on built-in type `TaskScope`"), 0);
}

// The ADMITTING TWIN of ROW 1 — the DECLARED members of the very same
// surface still read, and read the right value — is NOT a row of this file: it
// is green on the base arm as well as on the tip, so it is not a regression
// test for THIS fix (lane contract §7 / §19a). It lives with the fix's probe
// set, as a corpus candidate:
//
//   /var/tmp/bezel-scratch/r45-m86-ff1/probes/corpus-candidates/
//     cc01_cts_declared_member_still_reads.bzl
//     cc02_stopwatch_declared_members_still_read.bzl
//     cc03_mutex_declared_member_still_read.bzl
//
// (all compile and run on the base and on the tip, and print "False").
