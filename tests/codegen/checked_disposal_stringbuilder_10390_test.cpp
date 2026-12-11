// Codegen: checked disposal mode — `StringBuilder.ToString()` on a
// logically-disposed instance raises DisposedAccessException instead of
// crashing the process (issue #10390 / §28.2, v0.361).
//
// §28.2: "any instance member access on a logically-disposed instance — an
// instance method call (including interface and virtual dispatch), a property
// or indexer accessor invocation, or a field access through the reference —
// raises DisposedAccessException", and "the split between logical disposal and
// physical reclamation (§28.12) gives the implementation latitude to defer
// reclaiming a disposed instance's memory in checked mode (quarantine, delayed
// free) so that the flag remains readable after disposal".
//
// A `StringBuilder` IS a `bz_array_t` (its parts list), so its disposed flag
// is the array header's `disposed` byte. TWO defects made the access a crash
// rather than the mode's deterministic fault:
//
//  1. the EXPLICIT `Dispose()` released the builder with `bz_array_free`,
//     which FREES the header — so the flag could not be read, and the later
//     `ToString()` read freed memory (SIGSEGV in bz_sb_content_cps, the
//     builder's parts array);
//  2. the `ToString()` path had no §28.2 member-entry guard, so even a
//     quarantined builder answered with an empty string instead of raising.
//
// MEASURED on the base (r30-c1 @ 0ff064590, `bezelc --checked-disposal`):
// the issue's repro SIGSEGVs (rc 139). The row below is RED on the base
// (the crash is not a DisposedAccessException) and GREEN with the fix.
//
// The row uses the issue's own repro shape — a CONDITIONAL kill, so §28.2's
// "use after a dominating explicit disposal" compile error does not reject
// the program (the kill is conditional, so the use is not dominated). It
// prints `caught` from its catch arm, so the stdout oracle says the DISPOSED
// ACCESS was the fault that was caught.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotCheckedDisposal;

namespace {

// runChecked runs the program in CHECKED DISPOSAL MODE (§28.2 —
// DisposedAccessException on use-after-dispose) via the AOT harness — NOT the
// ASan memory net (runAotChecked); see support/aot_support.hpp.
JitResult runChecked(const std::string& program) {
    return runAotCheckedDisposal(program);
}

} // namespace


// ── §28.2: StringBuilder.ToString() on a disposed builder ────────────────

BEZEL_TEST(codegen_checked_disposal_stringbuilder_10390,
           spec_28_2_disposed_stringbuilder_tostring_raises) {
    // The issue's repro, with the access wrapped in a catch so the row
    // observes the FAULT rather than the process's exit code. On the base the
    // program SIGSEGVs (rc 139) — the read of the disposed builder's freed
    // parts array — where §28.2 requires the deterministic
    // DisposedAccessException.
    JitResult r = runChecked(
        "module M; class Program "
        "  public static method Main(): int "
        "    var sb := new StringBuilder(); "
        "    sb.Append(\"x\"); "
        "    var alias := sb; "
        "    var n := 1; "
        "    if n > 0 then sb.Dispose(); end; "
        "    try "
        "      Console.WriteLine(alias.ToString()); "
        "      return 0; "
        "    catch DisposedAccessException => "
        // §31.2.2 / §A.6 ArmBody: a catch arm's body has three forms — an
        // expression, a statement, or a `do` … `end` block. The `do` … `end`
        // form is the one that takes MORE THAN ONE statement.
        "      do "
        "        Console.WriteLine(\"caught\"); "
        "        return 1; "
        "      end "
        "    end; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 1);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\n"));
}
