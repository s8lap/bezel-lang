// Regression test for issue #10692 — the `Dispose` name over the three
// FFI-boundary CLASS heads' TYPE NAME (`CString.Dispose()`,
// `WString.Dispose()`, `RawBytes.Dispose()`) was ADMITTED with NO diagnostic
// at all, and the statement emitted NOTHING.
//
// SPEC §8.7 (v0.361), verbatim:
//
//   "`Dispose()` is a member of a class type, of an interface type that is or
//    extends `IDisposable` -- the interfaces `where T: IDisposable` admits --
//    and of an interface that declares `method Dispose();` itself, and of
//    nothing else."
//
// and, of the same section, "`Dispose()` is class-only. The compiler
// generates `IDisposable` on every non-static class. Static classes, records,
// enums, choices, primitives, and inline arrays do not implement
// `IDisposable`." So `Dispose` is an INSTANCE member, and the compiler
// generates it on every non-static class — the three FFI-boundary classes
// among them.
//
// SPEC §26.5 rule 2 (v0.361), verbatim:
//
//   "Through a type name (§2.7 rule 1) the chain resolves against the type's
//    nested types, enum constants and static members, declared or inherited
//    -- and a call or read `T.M` that none of them supplies names no member
//    and is the same compile error: an instance method of the name does not
//    supply it, there being no receiver."
//
// A TYPE NAME supplies an INSTANCE member to nothing, so `CString.Dispose()`
// names no member and is a compile error.
//
// THE HEADS. stdlib §10's preamble (v0.361): "`CString`, `WString`,
// `RawBytes`, `IntPtr`, and `UIntPtr` are FFI-boundary types. The first three
// are classes with `owned`-returning factory methods and idempotent
// `Dispose`" — §10.1 declares `CString`, §10.2 `WString` and §10.3
// `RawBytes`, each with a `destructor;` (the `Dispose` §8.7 generates).
// `IntPtr` / `UIntPtr` are §32.7 pointer-sized integer VALUE types (records),
// and a record has no `Dispose` member at all (§8.7) — their type-name
// spelling is already refused (#10684).
//
// THE DEFECT (silent acceptance). MEASURED on the base r30-c1 @ `a58e4fade`
// with a fresh `build/bezelc`: `CString.Dispose();` compiled with exit 0 and
// NO diagnostic of any severity.
//
// WHY. The refusal is §26.5 rule 2's, and it is drawn by the arm that reads
// the registry's METHOD declaration table (`common::builtinDeclaredMethod`):
// a head that DECLARES the name as an INSTANCE method is refused, and a
// STATIC member is not. The table carried the `Dispose` row for the two
// class heads it knew (`Random`, stdlib §2.7, and `StringBuilder`, stdlib
// §3.1) and for no FFI head, so §26.5 rule 2 had nothing to name for
// `CString` / `WString` / `RawBytes` and the access fell through to the
// unknown-member admission.
//
// EVERY row below is RED on the pre-fix compiler (the program COMPILED, with
// no diagnostic at all) and GREEN with the fix (refused with the specific
// diagnostic). The admitting twin — the INSTANCE spelling on a VALUE
// (`cs.Dispose()`, §8.7) — is GREEN on both arms and is therefore NOT a
// gtest row; it is a conformance-corpus candidate, in the lane's probe
// directory.
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's own repro: the `CString` spelling (stdlib §10.1's FFI-boundary
// class). The base compiled it CLEAN -- no diagnostic of any severity.
const char* kCStringDisposeProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    CString.Dispose();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §10.2's `WString` — the same shape, the same surface.
const char* kWStringDisposeProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    WString.Dispose();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// stdlib §10.3's `RawBytes` — the third of the three.
const char* kRawBytesDisposeProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    RawBytes.Dispose();\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The READ spelling of the same name (§26.5 rule 2 covers "a call or read
// `T.M`"). On the base it compiled with NO diagnostic at all either -- the
// #2434 "degraded to a zero-initialized value" note did not even appear,
// because the FFI class heads carry no member surface at all.
const char* kCStringDisposeReadProgram =
    "module App;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var f := CString.Dispose;\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The rejection every RAISE row below asserts: the driver rejected the
// program at compile time (a real source location -- not a crash, a timeout
// or a signal), and one of its diagnostics is an ERROR carrying the SPECIFIC
// text.
//
// The needles: the member that does not exist, the section that makes it a
// compile error (§3.4), the rule that says why (§26.5 rule 2), and the
// stdlib section that gives the head its `Dispose` (§8.7). The message names
// the head and the sections themselves, so a refusal that came from some
// OTHER check cannot satisfy them.
bool rejectedWith(const char* src, const std::vector<std::string>& needles) {
    JitResult r = runAot(src);
    if (!failedAtCompileTimeWithRealLocation(r)) return false;
    // The program did not RUN and emitted NOTHING: the base compiled it, and
    // it printed "ok". A refusal that let the program run would still be a
    // silent acceptance.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.stdoutText.find("ok") == std::string::npos);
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

// §8.7 / §26.5 rule 2 / stdlib §10.1 (v0.361): the `CString` class's TYPE
// NAME. The base compiled it CLEAN and the program ran.
BEZEL_TEST(sema_ffi_class_head_type_name_member_10692,
           cstring_type_name_dispose_is_refused_stdlib_10_1) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kCStringDisposeProgram,
        {"has no static method or property 'Dispose'", "\xC2\xA7" "3.4",
         "\xC2\xA7" "26.5 rule 2", "stdlib \xC2\xA7" "8.7"}));
}

// §8.7 / §26.5 rule 2 / stdlib §10.2 (v0.361): the `WString` class's TYPE
// NAME.
BEZEL_TEST(sema_ffi_class_head_type_name_member_10692,
           wstring_type_name_dispose_is_refused_stdlib_10_2) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kWStringDisposeProgram,
        {"has no static method or property 'Dispose'", "\xC2\xA7" "3.4",
         "\xC2\xA7" "26.5 rule 2", "stdlib \xC2\xA7" "8.7"}));
}

// §8.7 / §26.5 rule 2 / stdlib §10.3 (v0.361): the `RawBytes` class's TYPE
// NAME.
BEZEL_TEST(sema_ffi_class_head_type_name_member_10692,
           rawbytes_type_name_dispose_is_refused_stdlib_10_3) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kRawBytesDisposeProgram,
        {"has no static method or property 'Dispose'", "\xC2\xA7" "3.4",
         "\xC2\xA7" "26.5 rule 2", "stdlib \xC2\xA7" "8.7"}));
}

// §8.7 / §26.5 rule 2 / §27.6 / stdlib §10.1 (v0.361): the READ spelling of
// the same name. §26.5 rule 2 governs "a call or read `T.M`" alike, so the
// read names no member either -- and on the base it compiled with NO
// diagnostic at all.
BEZEL_TEST(sema_ffi_class_head_type_name_member_10692,
           cstring_type_name_dispose_read_is_refused_stdlib_10_1) {
    BEZEL_EXPECT_TRUE(rejectedWith(
        kCStringDisposeReadProgram,
        {"has no static method or property 'Dispose'", "\xC2\xA7" "3.4",
         "\xC2\xA7" "26.5 rule 2", "stdlib \xC2\xA7" "8.7"}));
}
