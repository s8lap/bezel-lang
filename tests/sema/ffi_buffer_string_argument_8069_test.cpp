// fix #8069 — sema: a Bezel `string` at an FFI-boundary-buffer target is
// refused (§32.5 / §32.6 / §5.1 / §32.10, v0.376).
//
// THE RULE.
//
// §32.5 (v0.376), *FFI-compatible types*, names the boundary types and then
// the ones it excludes: "Not allowed: Bezel `string` (use `CString` or
// `WString`)". §32.6 (v0.376), *String marshalling*: "`CString`, `WString`,
// and `RawBytes` are FFI-boundary types. They cannot be constructed or
// manipulated directly in ordinary Bezel code; the standard library provides
// explicit conversion functions." §5.1's implicit-conversion table is CLOSED
// and lists no row from `string` (or from any other type) to one of them —
// the honest spelling is stdlib §10.1–§10.3's explicit conversion
// (`CString.From(s)`, `WString.From(s)`, `RawBytes.From(bytes)`).
//
// §32.10 (v0.376), *Boundary contract*, is the compiler's own guarantee:
// "Arguments passed to an `extern` method are of the declared types." A
// Bezel `string` at an `extern` parameter declared `CString` is not an
// argument "of the declared type".
//
// THE DEFECT (MEASURED on the base `r44-w03` @ 8872d9a695).
//
// An FFI-boundary class has no user `TypeDecl`, so its TypeRef carries NO
// declaration, and every DECLARATION-KEYED arm of
// `ExprTC::checkAssignable` skipped the pair; the `extern` call site checked
// no argument at all (an extern callee is not a method callee, so
// `checkArgsAgainstParams` never ran for it). So:
//
//   strlen("hello")            -> COMPILES; prints 5
//   strlen(s)   (s: string)    -> COMPILES; prints 5
//   strlen(s)   (s: string?)   -> COMPILES; SEGFAULTS (exit 139)
//   strlen(5)                  -> COMPILES; SEGFAULTS (exit 139)
//   var x: CString := "hello"; -> COMPILES; `x.Length` prints 3 for
//                                 "hello world" — a BROKEN CString (the
//                                 string's bytes were never copied): a
//                                 SILENT WRONG VALUE
//   var x: CString := 5;       -> COMPILES; codegen then ABORTS with
//                                 "IR verification failed"
//   f("hello") at a `(CString) -> int` call through a function value
//                              -> COMPILES; prints 3
//
// THE FIX.
//
// ONE rule, in the house's §5.1 conversion check
// (`ExprTC::checkAssignable`): a target that names an FFI-boundary buffer
// admits its own head (identity, and §5.1's nullable lift) and `null` at a
// nullable target — nothing else. The `extern` call site asks that same
// question of the arguments at the FFI-boundary-buffer parameters, so the
// local initializer, the field store, the return, the ordinary method
// argument, the function-value call and the extern call are decided by ONE
// rule and cannot disagree.
//
// Cite: spec §32.5, §32.6, §32.10, §5.1, stdlib §10.1–§10.4, v0.376.
//
// ORACLE. Every row below is RED on the base (the program compiled) and
// GREEN on the tip (the program is refused with the §5.1 diagnostic). The
// ADMITTING shapes — the explicit conversion at the boundary, and `null` at a
// nullable parameter — are NOT rows here: they are green on the base, so a
// gtest row would pin nothing. They are corpus candidates
// (`probes/corpus-candidates/`), and the existing `codegen_ffi_*` rows keep
// covering the explicit-conversion path end to end.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The program's compile diagnostics, concatenated.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program is refused at a REAL source location, and the refusal names
// the FFI-boundary type the conversion table has no row to. The diagnostic
// also carries §5.1 (the closed table) and §32.6 (the explicit-conversion
// rule), so a wrong rule cannot produce this text.
void refusedAtTheFfiBoundary(const JitResult& r, const std::string& head) {
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find(head) != std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("§5.1") != std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("§32.6") != std::string::npos);
}

}  // namespace

// ── THE `extern` CALL SITE ───────────────────────────────────────────────────
// §32.10: "Arguments passed to an `extern` method are of the declared types."
// A string LITERAL at an `extern` parameter declared `CString` is not an
// argument of the declared type; §32.5 excludes the Bezel `string` at the
// boundary and §32.6 makes the conversion explicit.
//
// Pre-fix: compiles; the program prints 5 (the literal's bytes were
// marshalled as if they were a CString).
// Post-fix: refused with the §5.1 diagnostic naming `CString`.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           extern_cstring_param_rejects_string_literal) {
    auto r = runAot(
        "module M; "
        "extern \"c\" public method strlen(s: CString): long; end; "
        "public class C public static method Main(): int "
        "  Console.WriteLine(strlen(\"hello\")); "
        "  return 0; "
        "end Main; end C;");
    refusedAtTheFfiBoundary(r, "CString");
}

// The same refusal for a string VARIABLE — §32.5 excludes the Bezel `string`
// at the boundary whatever its spelling.
//
// Pre-fix: compiles; the program prints 5.
// Post-fix: refused.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           extern_cstring_param_rejects_string_variable) {
    auto r = runAot(
        "module M; "
        "extern \"c\" public method strlen(s: CString): long; end; "
        "public class C public static method Main(): int "
        "  var s := \"hello\"; "
        "  Console.WriteLine(strlen(s)); "
        "  return 0; "
        "end Main; end C;");
    refusedAtTheFfiBoundary(r, "CString");
}

// A NULLABLE string at a NULLABLE `CString?` parameter: §5.1's nullable
// conversion covers `null` → `CString?`, not a `string?` → `CString?`
// conversion — the source type is not the target type.
//
// Pre-fix: compiles; the program SEGFAULTS (exit 139) — the nullable string's
// bytes were marshalled as a CString and the null read was a wild pointer.
// Post-fix: refused.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           extern_nullable_cstring_param_rejects_nullable_string) {
    auto r = runAot(
        "module M; "
        "extern \"c\" public method strlen(s: CString?): long; end; "
        "public class C public static method Main(): int "
        "  var s: string? := null; "
        "  Console.WriteLine(strlen(s)); "
        "  return 0; "
        "end Main; end C;");
    refusedAtTheFfiBoundary(r, "CString");
}

// §32.5's list names THREE FFI-boundary buffers: `CString`, `WString` and
// `RawBytes` (stdlib §10.1–§10.3). Each is constructible only by the
// standard library's explicit conversion, so the rule is the same for each.
//
// Pre-fix: the program compiles (and links to `wcslen`).
// Post-fix: refused with the §5.1 diagnostic naming `WString`.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           extern_wstring_param_rejects_string_literal) {
    auto r = runAot(
        "module M; "
        "extern \"c\" public method wcslen(s: WString): long; end; "
        "public class C public static method Main(): int "
        "  Console.WriteLine(wcslen(\"hello\")); "
        "  return 0; "
        "end Main; end C;");
    refusedAtTheFfiBoundary(r, "WString");
}

// The third FFI-boundary buffer: `RawBytes` (stdlib §10.3), whose conversion
// is `RawBytes.From(bytes: Array<byte>)`.
//
// Pre-fix: the program compiles (the extern symbol does not exist, so the
// base never got past the link — the row still pins the SEMANTIC refusal).
// Post-fix: refused with the §5.1 diagnostic naming `RawBytes`.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           extern_rawbytes_param_rejects_string_literal) {
    auto r = runAot(
        "module M; "
        "extern \"c\" public method takes_bytes(b: RawBytes): int; end; "
        "public class C public static method Main(): int "
        "  Console.WriteLine(takes_bytes(\"hello\")); "
        "  return 0; "
        "end Main; end C;");
    refusedAtTheFfiBoundary(r, "RawBytes");
}

// ── THE §5.1 CONVERSION SITES ───────────────────────────────────────────────
// The same rule at the conversion sites that are NOT an extern call: a local
// initializer, an ordinary method argument, a function-value call.
//
// Pre-fix: `var x: CString := "hello";` compiles and `x.Length` prints 3 for
// "hello world" — the string's bytes were never copied, so the CString is
// BROKEN (a silent wrong value).
// Post-fix: refused with the §5.1 diagnostic naming `CString`.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           cstring_local_initializer_rejects_string_literal) {
    auto r = runAot(
        "module M; "
        "public class C public static method Main(): int "
        "  var x: CString := \"hello\"; "
        "  Console.WriteLine(x.Length); "
        "  return 0; "
        "end Main; end C;");
    refusedAtTheFfiBoundary(r, "CString");
}

// The NULLABLE target: §5.1's nullable conversion covers `null` → `CString?`,
// not `string` → `CString?`.
//
// Pre-fix: compiles.
// Post-fix: refused.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           cstring_nullable_local_initializer_rejects_string_literal) {
    auto r = runAot(
        "module M; "
        "public class C public static method Main(): int "
        "  var x: CString? := \"hello\"; "
        "  Console.WriteLine(\"ok\"); "
        "  return 0; "
        "end Main; end C;");
    refusedAtTheFfiBoundary(r, "CString");
}

// An ORDINARY method parameter declared `CString` — the §5.1 rule is the
// house's conversion check, so a method argument is refused exactly as a
// local initializer is.
//
// Pre-fix: compiles; the program prints 3 (the broken CString's length).
// Post-fix: refused.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           cstring_ordinary_method_param_rejects_string_literal) {
    auto r = runAot(
        "module M; "
        "public class C "
        "  public static method Use(c: CString): int return c.Length; end Use; "
        "  public static method Main(): int "
        "    Console.WriteLine(Use(\"hello\")); "
        "    return 0; "
        "  end Main; "
        "end C;");
    refusedAtTheFfiBoundary(r, "CString");
}

// A call THROUGH A FUNCTION VALUE whose parameter type is `CString` — the
// method-reference shape the issue names.
//
// Pre-fix: compiles; the program prints 3.
// Post-fix: refused.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           cstring_function_value_call_rejects_string_literal) {
    auto r = runAot(
        "module M; "
        "public class C "
        "  public static method Len(c: CString): int return c.Length; end Len; "
        "  public static method Main(): int "
        "    var f: (CString) -> int := Len; "
        "    Console.WriteLine(f(\"hello\")); "
        "    return 0; "
        "  end Main; "
        "end C;");
    refusedAtTheFfiBoundary(r, "CString");
}

// ── THE NON-STRING SOURCE AT THE SAME TARGET ────────────────────────────────
// §5.1's table is closed for EVERY source, not only for `string`: an `int` at
// a `CString` target has no row either.
//
// Pre-fix: `var x: CString := 5;` COMPILES and codegen then ABORTS with
// "IR verification failed" — a compiler crash on a program the spec refuses.
// Post-fix: refused with the §5.1 diagnostic.
BEZEL_TEST(sema_ffi_buffer_string_argument_8069,
           cstring_local_initializer_rejects_int) {
    auto r = runAot(
        "module M; "
        "public class C public static method Main(): int "
        "  var x: CString := 5; "
        "  Console.WriteLine(\"ok\"); "
        "  return 0; "
        "end Main; end C;");
    refusedAtTheFfiBoundary(r, "CString");
}
