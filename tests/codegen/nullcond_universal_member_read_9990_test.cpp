// Regression tests for issue #9990 — the `?.` spelling of a §8.1 universal
// member READ (`e?.ToString`, `e?.GetType`) was left UNTYPED, so a wrong-typed
// assignment COMPILED where the `.` spelling of the same access is refused.
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// language spec §8.1 declares the universal members (`ToString`, `GetType`,
// …) on every type. §7.5 rule 2 (v0.359): "`x?.M` resolves `M` as `x.M`
// does." — and "The result type is always nullable." The `.` spelling types
// `e.ToString` as `string` (and `e.GetType` as `Type`), so `var s: int :=
// e.ToString;` is REFUSED with §5.1's sentence.
//
// `ExprTC::resolveNullCondMember` (src/sema/ExprTypecheck_Calls.cpp) is a
// distinct resolver for a distinct AST node: a universal member has no
// MemberSymbol, so the §8.1 exemption let the access through and the `?.` node
// was left UNTYPED. `var s2: int := q?.ToString;` compiled (exit 0, only the
// #2434 degrade warning) and printed `0`.
//
// ── THE FIX ────────────────────────────────────────────────────────────────
//
// The `?.` resolver types the READ of `ToString` / `GetType` as the `.`
// spelling does, lifted to nullable per §7.5. Since #10910 `x.ToString` without
// parentheses is a reference to the method (§27.6), so the read is a
// `(() -> string)?`, and `x?.GetType` stays `Type?`. The CALL
// spelling (`q?.ToString()`) is typeCall's and is unchanged. The admitting
// shapes (`q?.ToString()` into `string?`, `?? ""`, chains, `?.GetHashCode()`,
// `?.Equals(x)`) are pinned by the conformance-corpus candidates, not here.

#include "support/aot_support.hpp"   // runAot — AOT test harness
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// True iff the run produced an Error containing `needle` AT 1-based `line`.
// runAot renders the location into the message ("<file>:<line>:<col>: <text>"),
// so the line is asserted on that prefix.
bool hasErrorAtLine(const std::string& program, const char* needle,
                    unsigned line) {
    auto r = runAot(program);
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity == bezel::Severity::Error &&
                d.message.find(needle) != std::string::npos &&
                d.message.find(".bzl:" + std::to_string(line) + ":") !=
                    std::string::npos)
            return true;
    }
    return false;
}

}  // namespace

// ── #9990 repro (the issue's, verbatim): a user exception class ───────────
//
// Before the fix: compiled (exit 0) with only the #2434 warning and printed 0.
BEZEL_TEST(codegen_nullcond_universal_member_read_9990,
           nullcond_tostring_read_into_int_refused_spec_7_5) {
    const std::string program =
        "module M;\n"                                                // 1
        "\n"                                                         // 2
        "public class ExH: Exception\n"                              // 3
        "  public constructor(m: string) base(m); end constructor;\n" // 4
        "end ExH;\n"                                                 // 5
        "\n"                                                         // 6
        "public class Program\n"                                     // 7
        "  public static method Main()\n"                            // 8
        "    using var s := new ExH(\"zz\");\n"                      // 9
        "    var q: ExH? := s;\n"                                    // 10
        "    var s2: int := q?.ToString;\n"                          // 11
        "    Console.WriteLine(s2);\n"                               // 12
        "  end Main;\n"                                              // 13
        "end Program;\n";
    BEZEL_EXPECT_TRUE(hasErrorAtLine(
        program,
        "the initializer for `s2` has a type that is not implicitly "
        "convertible to the target type (\xC2\xA7""5.1)",
        11));
}

// ── the same read on a BUILT-IN exception receiver ────────────────────────
//
// `e?.ToString` on a declaration-less `Exception` receiver takes the same
// path (the `.` spelling's read there is still untyped behind #3079, so only
// the `?.` spelling's answer is pinned here).
BEZEL_TEST(codegen_nullcond_universal_member_read_9990,
           nullcond_builtin_exception_tostring_read_refused_spec_7_5) {
    const std::string program =
        "module M;\n"                                                // 1
        "public class Program\n"                                     // 2
        "  public static method Main()\n"                            // 3
        "    using var e0 := new Exception(\"x\");\n"                // 4
        "    var e: Exception? := e0;\n"                             // 5
        "    var m: int := e?.ToString;\n"                           // 6
        "  end Main;\n"                                              // 7
        "end Program;\n";
    BEZEL_EXPECT_TRUE(hasErrorAtLine(
        program,
        "the initializer for `m` has a type that is not implicitly "
        "convertible to the target type (\xC2\xA7""5.1)",
        6));
}

// ── `GetType`, the other universal READ the `.` spelling types ────────────
//
// `e.GetType` is `Type`; its `?.` twin is `Type?`, so an `int` target is
// refused with §5.1's sentence.
BEZEL_TEST(codegen_nullcond_universal_member_read_9990,
           nullcond_gettype_read_into_int_refused_spec_7_5) {
    const std::string program =
        "module M;\n"                                                // 1
        "public class Program\n"                                     // 2
        "  public static method Main()\n"                            // 3
        "    using var e0 := new Exception(\"x\");\n"                // 4
        "    var e: Exception? := e0;\n"                             // 5
        "    var t: int := e?.GetType;\n"                            // 6
        "  end Main;\n"                                              // 7
        "end Program;\n";
    BEZEL_EXPECT_TRUE(hasErrorAtLine(
        program,
        "the initializer for `t` has a type that is not implicitly "
        "convertible to the target type (\xC2\xA7""5.1)",
        6));
}
