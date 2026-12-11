// Regression test for issue #10609 -- a BOGUS static member over the
// FFI-boundary `IntPtr` / `UIntPtr` was ADMITTED, and the read silently
// zero-degraded behind an `internal:` note.
//
// SPEC §32.7 "Pointers and `IntPtr`" (v0.361), verbatim:
//
//   "`IntPtr` is a compiler-intrinsic value type representing a pointer-sized
//    integer. `UIntPtr` is the unsigned counterpart, useful for `size_t`.
//
//    Members:
//
//    - `IntPtr.Zero` -- the null pointer (integer 0).
//    - `=` and `<>` for null tests.
//    - Explicit conversions to and from `long` and `ulong`."
//
// STDLIB §10.0 "`IntPtr` and `UIntPtr`" (v0.361) declares each of them as a
// compiler-intrinsic RECORD with a CLOSED member surface, verbatim:
//
//   public record IntPtr
//     public static readonly property Zero: IntPtr;
//     public method Equals(other: IntPtr): bool;
//     public override method GetHashCode(): int;
//     public static method operator =(a: IntPtr, b: IntPtr): bool;
//     public static method operator <>(a: IntPtr, b: IntPtr): bool;
//   end IntPtr;
//
// (`UIntPtr` declares the same four under its own type.) So `Zero` is the only
// named STATIC member of either type, and a name outside that block names no
// member of the type at all.
//
// THE DEFECT (silent acceptance). MEASURED on the base r30-c1 (`build/bezelc`,
// a fresh build of the base): `var p := IntPtr.Nope;` COMPILED with exit 0 and
// one `internal:` note only --
//
//   "internal: lowerLocalDecl's initializer expression failed to lower to a
//    value for this local's slot (degraded to a zero-initialized value) -- #2434"
//
// -- and the program RAN, with `p` set to 0. The CALL spelling
// `IntPtr.Nope();` compiled CLEAN (no diagnostic of any severity) and ran.
// `UIntPtr.Nope` behaved the same way. The compiler's own closed-surface
// table (`builtinRecordSurfaceReason`) had no row for either type, so the
// question "does the standard library declare this member?" was never asked.
//
// THE SIBLING SPELLINGS ARE ALREADY REFUSED, so these rows are the missing
// pair, not a new rule: `Guid.Nope` and `Random.Nope` are refused with the
// closed-surface diagnostic, `Math.Nope` with "'Math' has no static method or
// property 'Nope' (§3.4)", and `Encoding.X` (for an `X` that is not one of
// its four singletons) with "`Encoding` has no member `X`".
//
// Every RAISE row below is RED on the pre-fix compiler (the program COMPILED)
// and GREEN with the fix (refused with the specific diagnostic). The one
// boundary control is the STATIC member the standard library DOES declare --
// `IntPtr.Zero` -- which must keep compiling AND running; it is the admitting
// twin, and it carries the 200-iteration loop the leak check needs.
//
// The CONTROL is the suite's one, and it is RED under a plausible wrong fix:
// one that refuses `IntPtr.Zero` along with the bogus names (a table that
// forgot the stdlib §10.0 block's own static property), or one that refuses
// every member of the type.
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro: the module `App`, a `Program` class, and the bogus
// static member read in a local's initializer.
const char* kReadProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var p := IntPtr.Nope;\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same member used as a CALL -- the shape of issue #3021 / #3024's
// family ("a bogus static member call silently zero-degrades").
const char* kCallProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    IntPtr.Nope();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The UNSIGNED counterpart (stdlib §10.0 declares `UIntPtr` with the same
// four members).
const char* kUIntPtrProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var p := UIntPtr.Nope;\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The module NAMED after the type. §2.7 rule 1 resolves the leftmost segment
// `IntPtr` as a BARE NAME first, and §2.3 makes `IntPtr` an always-available
// name, so rule 1 finds the FFI-boundary TYPE and rule 2's module-prefix
// match never applies: the chain is an ordinary member access on `IntPtr`, and
// it must be refused with the SAME diagnostic (issue #10609's last note).
const char* kModuleNamedProgram =
    "module IntPtr;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var p := IntPtr.Nope;\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The BOUNDARY CONTROL: the static member stdlib §10.0 DOES declare. The
// program reads it 200 times and counts the null-pointer comparisons, so the
// observable is on stdout (200 > 255 is not the case here, but the exit code
// is 0 and the value is on stdout all the same) and the loop carries the leak
// check.
const char* kZeroProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var i := 0;\n"
    "    var hits := 0;\n"
    "    while i < 200 do\n"
    "      var p: IntPtr := IntPtr.Zero;\n"
    "      if p = IntPtr.Zero then\n"
    "        hits := hits + 1;\n"
    "      end if;\n"
    "      i := i + 1;\n"
    "    end;\n"
    "    Console.WriteLine(hits);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// Every diagnostic's text, one per line -- the input the leak census reads.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The rejection every RAISE row below asserts: the driver rejected the
// program at compile time (a real source location -- not a crash, a timeout
// or a signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text.
//
// The needles: the member that does not exist, the built-in type it was read
// over, the stdlib section that fixes the surface, and the revision of that
// section. The message names the type and the section itself, so a refusal
// that came from some OTHER check (a missing import, a shadowed name) cannot
// satisfy them.
bool rejectedWith(const char* src, const std::vector<std::string>& needles) {
    JitResult r = runAot(src);
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        bool all = true;
        for (const auto& n : needles)
            if (d.message.find(n) == std::string::npos) { all = false; break; }
        if (all) return true;
    }
    return false;
}

}  // namespace

// §32.7 / stdlib §10.0 (v0.361): the issue's own repro -- a bogus static
// member READ over `IntPtr`. The base compiled it (exit 0) and the read
// silently zero-degraded behind #2434's `internal:` note.
BEZEL_TEST(sema_builtin_closed_surface_intptr_10609,
           intptr_bogus_static_member_read_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kReadProgram,
        {"`Nope`", "built-in type `IntPtr`", "§10.0", "v0.361"}));
}

// §32.7 / stdlib §10.0 (v0.361): the CALL spelling of the same member -- the
// shape of issue #3021 / #3024's family. The base compiled it CLEAN (no
// diagnostic of any severity) and the program ran.
BEZEL_TEST(sema_builtin_closed_surface_intptr_10609,
           intptr_bogus_static_member_call_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kCallProgram,
        {"`Nope`", "built-in type `IntPtr`", "§10.0", "v0.361"}));
}

// §32.7 / stdlib §10.0 (v0.361): the UNSIGNED counterpart. stdlib §10.0
// declares `UIntPtr` with the same four members, so `UIntPtr.Nope` names no
// member of it either.
BEZEL_TEST(sema_builtin_closed_surface_intptr_10609,
           uintptr_bogus_static_member_read_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kUIntPtrProgram,
        {"`Nope`", "built-in type `UIntPtr`", "§10.0", "v0.361"}));
}

// §2.7 rule 1 / §2.3 / §32.7 / stdlib §10.0 (v0.361): the module NAMED after
// the type. §2.7 rule 1 resolves the bare `IntPtr` to the always-available
// FFI-boundary TYPE before §2.7 rule 2's module-prefix match, so the chain is
// an ordinary member access on `IntPtr` -- and it must be refused with the
// SAME diagnostic (issue #10609's last note). The base compiled it and the
// read zero-degraded.
BEZEL_TEST(sema_builtin_closed_surface_intptr_10609,
           module_named_intptr_bogus_static_member_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kModuleNamedProgram,
        {"`Nope`", "built-in type `IntPtr`", "§10.0", "v0.361"}));
}

// BOUNDARY CONTROL (the suite's one): the STATIC member stdlib §10.0 DOES
// declare -- `IntPtr.Zero`, the null pointer. It is the admitting twin of the
// rows above and must keep compiling AND running.
//
// RED under a plausible wrong fix: one that refuses `IntPtr.Zero` along with
// the bogus names (a closed-surface table that forgot stdlib §10.0's own
// static property), or one that refuses every member of the type.
//
// The program reads it 200 times, so the row also carries the loop the leak
// check needs; the value is on stdout and the exit code is 0.
BEZEL_TEST(sema_builtin_closed_surface_intptr_10609,
           intptr_zero_stays_admitted_stdlib_10_0) {
    JitResult r = runAotChecked(kZeroProgram);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    // 200 reads of `IntPtr.Zero`, each compared against `IntPtr.Zero` with
    // stdlib §10.0's `=` operator.
    BEZEL_EXPECT_EQ(r.stdoutText, "200\n");
    // LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(diagnosticText(r),
                                                   leakedBytes, leakedAllocs);
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: LeakSanitizer") ==
                      std::string::npos);
}
