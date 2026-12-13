// Regression test for issues #10684 and #10685 -- the names `Dispose` and
// `ReferenceEquals` reached through a BUILT-IN RECORD head's TYPE NAME
// (`IntPtr.Dispose()`, `Guid.Dispose()`, `Guid.ReferenceEquals(a, b)`) were
// ADMITTED with NO diagnostic at all, and the statement emitted nothing.
//
// The two issues are ONE over-broad exemption in the compiler's closed-surface
// table (`builtinRecordSurfaceReason`, `src/sema/ExprTypecheck_Calls.cpp`),
// split across two commits: #10684's rows are the `Dispose` spellings and
// #10685's are the `ReferenceEquals` spellings.
//
// SPEC §8.7 "Disposal" (v0.361), verbatim:
//
//   "`Dispose()` is class-only. The compiler generates `IDisposable` on every
//    non-static class. Static classes, records, enums, choices, primitives,
//    and inline arrays do not implement `IDisposable`."
//
// and, of the same section, "`Dispose()` is a member of a class type, of an
// interface type that is or extends `IDisposable` -- the interfaces
// `where T: IDisposable` admits -- and of an interface that declares
// `method Dispose();` itself, and of nothing else."
//
// SPEC §26.5 rule 2 (v0.361), verbatim:
//
//   "Through a type name (§2.7 rule 1) the chain resolves against the type's
//    nested types, enum constants and static members, declared or inherited
//    -- and a call or read `T.M` that none of them supplies names no member
//    and is the same compile error: an instance method of the name does not
//    supply it, there being no receiver."
//
// `Dispose` is an INSTANCE member (§8.7), so a TYPE NAME supplies it to no
// head at all -- neither the class heads nor the record heads. The class
// heads' type-name spelling (`Random.Dispose()`) is ALREADY refused, by
// §3.4's static-member rule ("'Random' has no static method or property
// 'Dispose'"); the record heads' spelling was the hole.
//
// The heads at issue are RECORDS, each with a CLOSED member surface:
// stdlib §10.0 declares `IntPtr` and `UIntPtr` (`public record IntPtr`,
// stdlib §2.6 declares `Guid`, stdlib §2.5 declares `DateTime`), and §8.7
// gives a record no `Dispose` member at all.
//
// THE DEFECT (silent acceptance). MEASURED on the base r30-c1 @
// `936197f4f` with a fresh `build/bezelc`:
//
//   IntPtr.Dispose();      -> exit 0, NO diagnostic, the program prints "ok"
//   UIntPtr.Dispose();     -> exit 0, NO diagnostic
//   DateTime.Dispose();    -> exit 0, NO diagnostic
//   Guid.Dispose();        -> exit 0, NO diagnostic
//   var f := IntPtr.Dispose;  -> exit 0, the #2434 "degraded to a
//                                 zero-initialized value" warning only
//
// The spelling over a USER record's type name (`R.Dispose()`) is ALREADY
// refused, and so is the class head's (`Random.Dispose()`); these rows are
// the missing built-in-record half, not a new rule.
//
// The refusal is the closed-surface one the same table already draws for a
// name outside a built-in's stdlib surface (`IntPtr.Nope`, #10609): "no
// member `Dispose` on built-in type `IntPtr`: stdlib §10.0 (v0.361) declares
// `IntPtr` with a closed member surface and `Dispose` is not on it ...".
//
// EVERY row below is RED on the pre-fix compiler (the program COMPILED, or
// compiled with a warning only) and GREEN with the fix (refused with the
// specific diagnostic). The admitting twins -- the class head's type name
// (`Random.ReferenceEquals`, §11.7) and a class VALUE's generated `Dispose`
// (`new Random().Dispose()`, §8.7) -- are GREEN on both arms and are
// therefore NOT gtest rows; they are conformance-corpus candidates, in the
// lane's probe directory.
//
// ── issue #10685: the SAME table, the sibling name ─────────────────────────
//
// SPEC §8.1 (v0.361) declares the root `Object` with FOUR instance members
// and ONE static:
//
//   public static method ReferenceEquals(a: Object?, b: Object?): bool;
//
// SPEC §11.7 (v0.361): "`Object`'s static `ReferenceEquals` (§8.1) is
// inherited by a static class as by every class" -- so a CLASS type name
// supplies it. A RECORD does not: §8.1 (v0.361) says "records, enums,
// choices, primitives, inline arrays, and the unit type derive via boxing
// (§8.6) when used in `Object`-typed positions", so a record reaches `Object`
// by BOXING -- in an `Object`-typed position, not through an inheritance
// chain -- and inherits NO static.
//
// The compiler's own diagnostic for a USER record's type name says the same
// thing ("no member `ReferenceEquals` on type `R` (§11.3, §12.1, §26.5 rule
// 2) ... §8.1 declares it as the ONE static of the root `Object`, which
// §11.7 has every CLASS inherit, while a record, an enum and a choice reach
// `Object` by BOXING (§8.6) ... so they inherit no static -- write
// `Object.ReferenceEquals(a, b)`"). The built-in record heads are
// DECLARATION-LESS, so that refusal -- which is gated on the receiver
// having an `ast::TypeDecl` -- never fired for them, and the closed-surface
// table's exemption admitted them instead.
//
// MEASURED on the base r30-c1 @ `936197f4f` with a fresh `build/bezelc`:
//
//   Guid.ReferenceEquals(null, null);                -> exit 0, NO diagnostic
//   DateTime.ReferenceEquals(null, null);             -> exit 0, NO diagnostic
//   UIntPtr.ReferenceEquals(null, null);              -> exit 0, NO diagnostic
//   IntPtr.ReferenceEquals(IntPtr.Zero, IntPtr.Zero); -> exit 0, NO diagnostic
//   var f := Guid.ReferenceEquals;                    -> exit 0, the #2434
//                                                        "degraded to a
//                                                        zero-initialized
//                                                        value" warning only
//
// while `R.ReferenceEquals(null, null);` (a USER record) is refused and
// `Random.ReferenceEquals(null, null);` / `StringBuilder.ReferenceEquals
// (null, null);` (the CLASS heads) are correctly ADMITTED (§11.7).
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's own repro: the `IntPtr` spelling (stdlib §10.0's FFI record,
// §32.7). The base compiled it CLEAN -- no diagnostic of any severity -- and
// the program ran, printing "ok".
const char* kIntPtrDisposeProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    IntPtr.Dispose();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The UNSIGNED counterpart (stdlib §10.0 declares `UIntPtr` with the same
// closed surface).
const char* kUIntPtrDisposeProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    UIntPtr.Dispose();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §2.6's `Guid` -- a `public record` with a closed member surface.
const char* kGuidDisposeProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Guid.Dispose();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §2.5's `DateTime` -- a `public record` with a closed member surface.
const char* kDateTimeDisposeProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    DateTime.Dispose();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The READ spelling of the same name (§26.5 rule 2 covers "a call or read
// `T.M`"). On the base it compiled with the #2434 "degraded to a
// zero-initialized value" warning only -- a silent acceptance behind a
// note that is not an error.
const char* kIntPtrDisposeReadProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var f := IntPtr.Dispose;\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// ── issue #10685: the sibling name, the same table ─────────────────────────
//
// stdlib §2.6's `Guid` -- a `public record` with a closed member surface.
const char* kGuidRefEqProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Guid.ReferenceEquals(null, null);\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §2.5's `DateTime` -- a `public record` with a closed member surface.
const char* kDateTimeRefEqProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    DateTime.ReferenceEquals(null, null);\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §10.0's UNSIGNED FFI record.
const char* kUIntPtrRefEqProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    UIntPtr.ReferenceEquals(null, null);\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §10.0's FFI record, with arguments of its own type.
const char* kIntPtrRefEqProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    IntPtr.ReferenceEquals(IntPtr.Zero, IntPtr.Zero);\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The READ spelling of the same name (§26.5 rule 2 covers "a call or read
// `T.M`"). On the base it compiled with the #2434 "degraded to a
// zero-initialized value" warning only -- a silent acceptance behind a note
// that is not an error.
const char* kGuidRefEqReadProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var f := Guid.ReferenceEquals;\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The rejection every RAISE row below asserts: the driver rejected the
// program at compile time (a real source location -- not a crash, a timeout
// or a signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text.
//
// The needles: the member that does not exist, the built-in type it was
// reached through, the stdlib section that fixes the surface, and the
// revision of that section. The message names the type and the section
// itself, so a refusal that came from some OTHER check (a missing import, a
// shadowed name, §3.4's static-member rule) cannot satisfy them.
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

// §8.7 / §26.5 rule 2 / stdlib §10.0 (v0.361): the `Dispose` name over the
// FFI-boundary `IntPtr` record's TYPE NAME. The base compiled it CLEAN and
// the program ran.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           intptr_type_name_dispose_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kIntPtrDisposeProgram,
        {"`Dispose`", "built-in type `IntPtr`", "§10.0", "v0.361"}));
}

// §8.7 / §26.5 rule 2 / stdlib §10.0 (v0.361): the UNSIGNED counterpart.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           uintptr_type_name_dispose_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kUIntPtrDisposeProgram,
        {"`Dispose`", "built-in type `UIntPtr`", "§10.0", "v0.361"}));
}

// §8.7 / §26.5 rule 2 / stdlib §2.6 (v0.361): the `Guid` record's TYPE NAME.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           guid_type_name_dispose_is_refused_stdlib_2_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kGuidDisposeProgram,
        {"`Dispose`", "built-in type `Guid`", "§2.6", "v0.361"}));
}

// §8.7 / §26.5 rule 2 / stdlib §2.5 (v0.361): the `DateTime` record's TYPE
// NAME.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           datetime_type_name_dispose_is_refused_stdlib_2_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kDateTimeDisposeProgram,
        {"`Dispose`", "built-in type `DateTime`", "§2.5", "v0.361"}));
}

// §8.7 / §26.5 rule 2 / §27.6 / stdlib §10.0 (v0.361): the READ spelling of
// the same name. §26.5 rule 2 governs "a call or read `T.M`" alike, so the
// read names no member either -- and on the base it compiled with the #2434
// "degraded to a zero-initialized value" warning only.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           intptr_type_name_dispose_read_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kIntPtrDisposeReadProgram,
        {"`Dispose`", "built-in type `IntPtr`", "§10.0", "v0.361"}));
}

// §8.1 / §11.7 / §8.6 / §26.5 rule 2 / stdlib §2.6 (v0.361): the root's ONE
// static, named through the `Guid` RECORD's TYPE NAME. A record reaches
// `Object` by BOXING (§8.6), so it inherits no static -- and the base
// compiled the call CLEAN and the program ran.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           guid_type_name_reference_equals_is_refused_stdlib_2_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kGuidRefEqProgram,
        {"`ReferenceEquals`", "built-in type `Guid`", "§2.6", "v0.361"}));
}

// §8.1 / §11.7 / §8.6 / §26.5 rule 2 / stdlib §2.5 (v0.361): the same name
// through the `DateTime` record's TYPE NAME.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           datetime_type_name_reference_equals_is_refused_stdlib_2_5) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kDateTimeRefEqProgram,
        {"`ReferenceEquals`", "built-in type `DateTime`", "§2.5", "v0.361"}));
}

// §8.1 / §11.7 / §8.6 / §26.5 rule 2 / stdlib §10.0 (v0.361): the UNSIGNED
// FFI record's TYPE NAME.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           uintptr_type_name_reference_equals_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kUIntPtrRefEqProgram,
        {"`ReferenceEquals`", "built-in type `UIntPtr`", "§10.0", "v0.361"}));
}

// §8.1 / §11.7 / §8.6 / §26.5 rule 2 / stdlib §10.0 (v0.361): the FFI
// record's TYPE NAME, with arguments of its own type.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           intptr_type_name_reference_equals_is_refused_stdlib_10_0) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kIntPtrRefEqProgram,
        {"`ReferenceEquals`", "built-in type `IntPtr`", "§10.0", "v0.361"}));
}

// §8.1 / §11.7 / §8.6 / §26.5 rule 2 / §27.6 / stdlib §2.6 (v0.361): the
// READ spelling of the same name. On the base it compiled with the #2434
// "degraded to a zero-initialized value" warning only.
BEZEL_TEST(sema_builtin_record_head_type_name_member_10684,
           guid_type_name_reference_equals_read_is_refused_stdlib_2_6) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kGuidRefEqReadProgram,
        {"`ReferenceEquals`", "built-in type `Guid`", "§2.6", "v0.361"}));
}
