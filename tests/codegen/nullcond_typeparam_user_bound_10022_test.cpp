// Regression tests for issue #10022 — the `?.` spelling of a member on a
// TYPE-PARAMETER receiver bound to a USER interface or class
// (`e: T?` under `where T: IHasCode` / `where T: Base`).
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// language spec §14.2 (v0.361): inside a generic body, a type parameter's
// surface is what its constraints establish ("T's surface includes IFoo's
// members"). §7.5 rule 2 (v0.359): "`x?.M` resolves `M` as `x.M` does", and
// "the result type is always nullable". The `.` spelling resolves a member
// through the bound's declaration; the `?.` spelling resolved it only against
// the receiver TypeRef's own declaration, which a bare `T` does not have:
//
//   * a member the bound DECLARES (`e?.Code`) was left untyped and lowered to
//     nothing behind the #2491 warning — it read 0 where `e.Code` reads 7;
//   * a member the bound does NOT declare (`e?.Bogus`, over `T: IFoo`,
//     `T: <user class>` or `T: class`) compiled silently, where the `.`
//     spelling is refused with the bare-type-parameter sentence (§3.6 rule 2 /
//     §14.2).
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The `?.` resolver walks the type parameter's constraint bounds as the `.`
// spelling does and types the member found (lifted to nullable, §7.5); an
// unestablished member is judged by the `.` resolver itself and refused with
// its sentence; codegen lowers the generic template body's read to its dead
// value silently, as the `.` spelling does.

#include <cstdlib>

#include "support/aot_support.hpp"   // runAot — AOT test harness
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// 1-based line of the first Error whose message contains `needle`, or 0. The
// harness hands the compiler's diagnostics back as text
// ("<path>.bzl:<line>:<col>: <message>"), so the line is parsed from it.
unsigned errorLine(const std::string& program, const char* needle) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error ||
                d.message.find(needle) == std::string::npos)
            continue;
        const auto at = d.message.find(".bzl:");
        if (at == std::string::npos) return 0;
        return static_cast<unsigned>(
            std::strtoul(d.message.c_str() + at + 5, nullptr, 10));
    }
    return 0;
}

}  // namespace

// ── the issue's repro A (verbatim shape): a declared property ─────────────
//
// §14.2 + §7.5 rule 2. Before the fix: `7`, `0`, `0`.
BEZEL_TEST(codegen_nullcond_typeparam_user_bound_10022,
           nullcond_property_through_interface_bound_reads_the_member) {
    auto r = runAot(
        "module M;\n"
        "public interface IHasCode\n"
        "  readonly property Code: int;\n"
        "end IHasCode;\n"
        "public class Impl: IHasCode\n"
        "  public constructor() end constructor;\n"
        "  public property Code: int => 7;\n"
        "end Impl;\n"
        "public class Program\n"
        "  static method A<T>(e: T): int where T: IHasCode\n"
        "    return e.Code;\n"
        "  end A;\n"
        "  static method B<T>(e: T?): int where T: IHasCode\n"
        "    return e?.Code ?? -1;\n"
        "  end B;\n"
        "  public static method Main()\n"
        "    using var a := new Impl();\n"
        "    Console.WriteLine(A<Impl>(a));\n"
        "    Console.WriteLine(B<Impl>(a));\n"
        "    Console.WriteLine(B<Impl>(null));\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n7\n-1\n");
}

// ── a METHOD call through an interface bound, and a CLASS bound ───────────
//
// §14.2 + §7.5 rule 2: `e?.Add(5)` / `e?.Size` / `e?.Twice(4)` read the
// bound's member exactly as `e.Add(5)` does; a null receiver yields null.
BEZEL_TEST(codegen_nullcond_typeparam_user_bound_10022,
           nullcond_call_through_interface_bound_and_class_bound_members) {
    auto r = runAot(
        "module M;\n"
        "public interface IFoo\n"
        "  method Add(n: int): int;\n"
        "end IFoo;\n"
        "public class Impl: IFoo\n"
        "  public constructor() end constructor;\n"
        "  public method Add(n: int): int\n"
        "    return n + 100;\n"
        "  end Add;\n"
        "end Impl;\n"
        "public class Base\n"
        "  public constructor() end constructor;\n"
        "  public property Size: int => 5;\n"
        "  public property Tag: string => \"tg\";\n"
        "  public method Twice(n: int): int\n"
        "    return n * 2;\n"
        "  end Twice;\n"
        "end Base;\n"
        "public class Program\n"
        "  static method C<T>(e: T?): int where T: IFoo\n"
        "    return e?.Add(5) ?? -1;\n"
        "  end C;\n"
        "  static method Z<T>(e: T?): int where T: Base\n"
        "    return e?.Size ?? -1;\n"
        "  end Z;\n"
        "  static method G<T>(e: T?): string where T: Base\n"
        "    return e?.Tag ?? \"none\";\n"
        "  end G;\n"
        "  static method W<T>(e: T?): int where T: Base\n"
        "    return e?.Twice(4) ?? -1;\n"
        "  end W;\n"
        "  public static method Main()\n"
        "    using var a := new Impl();\n"
        "    using var b := new Base();\n"
        "    Console.WriteLine(C<Impl>(a));\n"
        "    Console.WriteLine(C<Impl>(null));\n"
        "    Console.WriteLine(Z<Base>(b));\n"
        "    Console.WriteLine(Z<Base>(null));\n"
        "    Console.WriteLine(G<Base>(b));\n"
        "    Console.WriteLine(G<Base>(null));\n"
        "    Console.WriteLine(W<Base>(b));\n"
        "    Console.WriteLine(W<Base>(null));\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "105\n-1\n5\n-1\ntg\nnone\n8\n-1\n");
}

// ── a GENERIC user bound: the member is read at the BOUND's arguments ─────
//
// §14.1 / §14.2: `where T: IBox<int>` makes `e?.Value` / `e?.Get()` an `int?`
// (the declared `V` read at `int`), so `?? -1` is an int coalesce. Before the
// fix the access was untyped and read 0.
BEZEL_TEST(codegen_nullcond_typeparam_user_bound_10022,
           nullcond_member_through_generic_interface_bound_is_read_at_bound_args) {
    auto r = runAot(
        "module M;\n"
        "public interface IBox<V>\n"
        "  readonly property Value: V;\n"
        "  method Get(): V;\n"
        "end IBox;\n"
        "public class IntBox: IBox<int>\n"
        "  public constructor() end constructor;\n"
        "  public property Value: int => 41;\n"
        "  public method Get(): int\n"
        "    return 42;\n"
        "  end Get;\n"
        "end IntBox;\n"
        "public class Program\n"
        "  static method V<T>(e: T?): int where T: IBox<int>\n"
        "    return e?.Value ?? -1;\n"
        "  end V;\n"
        "  static method GV<T>(e: T?): int where T: IBox<int>\n"
        "    return e?.Get() ?? -1;\n"
        "  end GV;\n"
        "  public static method Main()\n"
        "    using var a := new IntBox();\n"
        "    Console.WriteLine(V<IntBox>(a));\n"
        "    Console.WriteLine(V<IntBox>(null));\n"
        "    Console.WriteLine(GV<IntBox>(a));\n"
        "    Console.WriteLine(GV<IntBox>(null));\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "41\n-1\n42\n-1\n");
}

// ── a member a user bound declares, beside a built-in exception bound ─────
//
// §14.2: every constraint contributes its surface. `where T: Exception,
// IHasCode` brings both `Message` (§31.4) and `Code`.
BEZEL_TEST(codegen_nullcond_typeparam_user_bound_10022,
           nullcond_user_member_beside_exception_bound) {
    auto r = runAot(
        "module M;\n"
        "public interface IHasCode\n"
        "  readonly property Code: int;\n"
        "end IHasCode;\n"
        "public class MyEx: Exception, IHasCode\n"
        "  public constructor(m: string) base(m); end constructor;\n"
        "  public property Code: int => 7;\n"
        "end MyEx;\n"
        "public class Program\n"
        "  static method C<T>(e: T?): int where T: Exception, IHasCode\n"
        "    return e?.Code ?? -1;\n"
        "  end C;\n"
        "  public static method Main()\n"
        "    using var a := new MyEx(\"boom\");\n"
        "    Console.WriteLine(C<MyEx>(a));\n"
        "    Console.WriteLine(C<MyEx>(null));\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n-1\n");
}

// ── the issue's repro B: a member the bound does NOT declare is refused ───
//
// §7.5 rule 2 + §14.2 + §3.6 rule 2: `e?.Bogus` is refused with the `.`
// spelling's own sentence, at the access's line — over a user interface bound,
// a user class bound, and a bare `class` bound. Before the fix: compiled with
// only the #2491 warning.
BEZEL_TEST(codegen_nullcond_typeparam_user_bound_10022,
           nullcond_unestablished_member_on_user_bound_refused_spec_14_2) {
    const char* kNeedle =
        "no member `Bogus` on bare type parameter `T`: a bare type "
        "parameter exposes only the members its constraints establish "
        "(\xC2\xA7""3.6 rule 2 / \xC2\xA7""14.2)";
    const char* kTail =
        "  public static method Main() end Main;\n"
        "end Program;\n";
    // `where T: IFoo` (user interface) — the `?.` access is on line 6.
    BEZEL_EXPECT_EQ(errorLine(
        std::string(
            "module M;\n"
            "public interface IFoo\n"
            "  readonly property Code: int;\n"
            "end IFoo;\n"
            "public class Program\n"
            "  static method A<T>(e: T?): string where T: IFoo return e?.Bogus ?? \"n\"; end A;\n") +
        kTail, kNeedle), 6u);
    // `where T: Base` (user class).
    BEZEL_EXPECT_EQ(errorLine(
        std::string(
            "module M;\n"
            "public class Base\n"
            "  public constructor() end constructor;\n"
            "end Base;\n"
            "public class Program\n"
            "  static method A<T>(e: T?): string where T: Base return e?.Bogus ?? \"n\"; end A;\n") +
        kTail, kNeedle), 6u);
    // `where T: class` (no declared surface at all).
    BEZEL_EXPECT_EQ(errorLine(
        std::string(
            "module M;\n"
            "public class Program\n"
            "  static method A<T>(e: T?): string where T: class return e?.Bogus ?? \"n\"; end A;\n") +
        kTail, kNeedle), 3u);
    // The call spelling is refused too, as `e.Bogus()` is.
    BEZEL_EXPECT_EQ(errorLine(
        std::string(
            "module M;\n"
            "public interface IFoo\n"
            "  readonly property Code: int;\n"
            "end IFoo;\n"
            "public class Program\n"
            "  static method A<T>(e: T?): int where T: IFoo return e?.Bogus() ?? 0; end A;\n") +
        kTail, kNeedle), 6u);
}
