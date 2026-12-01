// Regression tests for issue #9999 — the `?.` spelling of a §31.4 surface
// member on a TYPE-PARAMETER receiver bound to a built-in exception
// (`e: T` under `where T: Exception`).
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// language spec §14.2 (v0.361): inside a generic body, a type parameter's
// surface is what its constraints establish — a `where T: Exception` bound
// brings spec §31.4's surface (`Message`, `StackTrace`, `CauseChain`,
// `SupersededChain`) with it. §7.5 rule 2 (v0.359): "`x?.M` resolves `M` as
// `x.M` does", and "the result type is always nullable". The `.` spelling
// (`e.Message`) is admitted and reads the message.
//
// The `?.` spelling was wrong in two ways:
//
//   * SEMA, a FALSE REJECTION. fix #9942's `?.` closed-surface refusal keys on
//     the receiver type NAME ending in `Exception`, and does not exclude an
//     in-scope type parameter: `where TException: Exception` +
//     `e?.Message` was refused with "no member `Message` on `TException`;
//     documented surface: …".
//   * SEMA + CODEGEN, a SILENT DEGRADE. A type parameter NOT named like an
//     exception (`T`) was not refused, but the `?.` node was left UNTYPED
//     (only stdlib §2.15's three fault-location members had a type-parameter
//     arm, fix #9941) and the `?.` header-read arm saw the placeholder `T`
//     rather than the substituted type — so the read lowered to NOTHING behind
//     the #2491 warning and the function returned the zero/empty value.
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The `?.` resolver types the whole §31.4 surface the bound establishes (the
// `.` spelling's #6757 switch, lifted to nullable per §7.5), the #9942
// name-keyed refusal no longer judges a type parameter by its NAME, and the
// codegen header-read arm resolves the receiver through the active
// monomorphization binding first, as the `.` spelling does. A member the bound
// does NOT establish keeps being refused — now with the `.` spelling's own
// bare-type-parameter sentence (§3.6 rule 2 / §14.2), for either name.

#include "support/aot_support.hpp"   // runAot — AOT test harness
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

bool hasError(const std::string& program, const char* needle) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
                d.message.find(needle) != std::string::npos)
            return true;
    }
    return false;
}

}  // namespace

// ── #9999 repro (verbatim shape): `TException: Exception`, `e?.Message` ───
//
// Before the fix: refused with "no member `Message` on `TException`; …".
BEZEL_TEST(codegen_exception_nullcond_typeparam_9999,
           nullcond_message_on_typeparam_named_exception_reads_the_message) {
    auto r = runAot(
        "module M; "
        "public class MyEx: Exception "
        "  public constructor(m: string) base(m); end constructor; "
        "end MyEx; "
        "public class Program "
        "  static method G<TException>(e: TException): string "
        "      where TException: Exception "
        "    return e?.Message ?? \"n\"; "
        "  end G; "
        "  public static method Main() "
        "    using var a := new MyEx(\"boom\"); "
        "    Console.WriteLine(G<MyEx>(a)); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "boom\n");
}

// ── the same read through a type parameter NOT named like an exception ────
//
// Before the fix: compiled with only the #2491 warning and printed an empty
// line for the non-null receiver (the read lowered to nothing); the null
// receiver must give the `?? "n"` default (§7.5: "returns null if `x` is
// null").
BEZEL_TEST(codegen_exception_nullcond_typeparam_9999,
           nullcond_message_on_plain_typeparam_reads_the_message_and_null) {
    auto r = runAot(
        "module M; "
        "public class MyEx: Exception "
        "  public constructor(m: string) base(m); end constructor; "
        "end MyEx; "
        "public class Program "
        "  static method G<T>(e: T?): string where T: Exception "
        "    return e?.Message ?? \"n\"; "
        "  end G; "
        "  public static method Main() "
        "    using var a := new MyEx(\"boom\"); "
        "    Console.WriteLine(G<MyEx>(a)); "
        "    Console.WriteLine(G<MyEx>(null)); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "boom\nn\n");
}

// ── a member the bound does NOT establish is still refused ────────────────
//
// §14.2: "inside a generic body, `T`'s surface is what its constraints
// establish". `Bogus` is not on `Exception`'s §31.4 surface, so `e?.Bogus`
// is refused with the `.` spelling's bare-type-parameter sentence — for the
// exception-named parameter (which the #9942 gate used to refuse with a
// different, misleading "documented surface" sentence) and for `T` (which
// compiled silently).
BEZEL_TEST(codegen_exception_nullcond_typeparam_9999,
           nullcond_unestablished_member_on_typeparam_refused_spec_14_2) {
    const char* kNeedleTException =
        "no member `Bogus` on bare type parameter `TException`: a bare type "
        "parameter exposes only the members its constraints establish "
        "(\xC2\xA7""3.6 rule 2 / \xC2\xA7""14.2)";
    const char* kNeedleT =
        "no member `Bogus` on bare type parameter `T`: a bare type "
        "parameter exposes only the members its constraints establish "
        "(\xC2\xA7""3.6 rule 2 / \xC2\xA7""14.2)";
    BEZEL_EXPECT_TRUE(hasError(
        "module M; "
        "public class Program "
        "  static method G<TException>(e: TException?): string "
        "      where TException: Exception "
        "    return e?.Bogus ?? \"n\"; "
        "  end G; "
        "  public static method Main() end Main; "
        "end Program;",
        kNeedleTException));
    BEZEL_EXPECT_TRUE(hasError(
        "module M; "
        "public class Program "
        "  static method G<T>(e: T?): string where T: Exception "
        "    return e?.Bogus ?? \"n\"; "
        "  end G; "
        "  public static method Main() end Main; "
        "end Program;",
        kNeedleT));
}
