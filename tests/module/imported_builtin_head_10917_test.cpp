// Cross-module rows for #10917: a built-in value type with no TypeSymbol that
// is named by an IMPORTED member (`Span<T>`, `JsonOptions`, …) is the
// same type the importer would name itself (spec §2.8.2 clause 1, v0.368: every
// well-formed use of the module's public surface type-checks and means what it
// means in the declaring module).
//
// ── THE BUG ────────────────────────────────────────────────────────────────
//
// A written `Span<T>` carries an `astNode` that names it, and many readers in
// sema and codegen identify a built-in through that node. ModuleLoader rebuilt
// an imported one with the name only in `importedName`. So a `var` inferred
// from an imported member had no built-in identity: the statements that used it
// were dropped behind a #3079 `internal:` warning, a write through an imported
// read-only span was accepted and dropped, and `JsonOptions` crashed the
// compiler.
//
// ── ORACLE ─────────────────────────────────────────────────────────────────
//
// `runAotModules`: the two-module AOT path, the only one that produces the
// imported TypeRef. Every running row asserts the exact stdout.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

namespace bezel::module {
namespace {

constexpr const char* kLib10917 =
    "module Lib10917; "
    "import System; "
    "import System.Collections.Generic; "
    "import System.Serialization; "
    "public class H10917 "
    "  public owned Buf: OwningBuffer<int>; "
    "  public owned Arr: Array<int>; "
    "  public Str: string; "
    "  public constructor() "
    "    Buf := new OwningBuffer<int>(2); Buf[0] := 7; Buf[1] := 8; "
    "    Arr := new Array<int>(); Arr.Add(5); Arr.Add(6); "
    "    Str := \"hello\"; "
    "  end constructor; "
    "  public method Get(): Span<int> => new Span<int>(Buf, 0, 2); "
    "  public property Ro: ReadOnlySpan<int> => new ReadOnlySpan<int>(Buf, 0, 2); "
    "  public method Items(): ArraySpan<int> => Arr.AsSpan(); "
    "  public method RoItems(): ReadOnlyArraySpan<int> => Arr.AsReadOnlySpan(); "
    "  public method Text(): ReadOnlyStringSpan => Str.AsSpan(); "
    "  public method Sum(s: Span<int>): int => s[0] + s[1]; "
    "  public static method Apply(f: (Span<int>) -> int, s: Span<int>): int "
    "    => f(s); "
    "  public static method Options(): JsonOptions "
    "    => new JsonOptions(true, 3, false, false, 9); "
    "end H10917; "
    "public extension H10917 "
    "  public method Tail(): Span<int> => new Span<int>(this.Buf, 1, 1); "
    "end extension; "
    "public class Box10917<Guid> "
    "  public V: Guid; "
    "  public constructor(v: Guid) V := v; end constructor; "
    "  public method Get(): Guid => V; "
    "end Box10917;";

test::JitResult run10917(const std::string& body) {
    const std::string app =
        "module App10917; "
        "import System; "
        "import System.Serialization; "
        "import Lib10917; "
        "class C10917 public static method Main(): int "
        "  using var h := new H10917(); "
        "  " + body + " "
        "  return 0; "
        "end Main; end C10917;";
    return test::runAotModules({{"Lib10917", kLib10917}, {"App10917", app}},
                               "App10917");
}

void expectOutput10917(const std::string& body, const std::string& out) {
    auto r = run10917(body);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro: `var` from an imported method, property and extension
// method returning a span view. Every statement that used the local was dropped.
BEZEL_TEST(imported_builtin_head_10917,
           imported_span_results_are_usable_spec_2_8_2) {
    expectOutput10917(
        "var s := h.Get(); "
        "Console.WriteLine(s.Length); "
        "for var x in s do Console.WriteLine(x); end; "
        "var sl := s.Slice(1, 1); Console.WriteLine(sl[0]); "
        "var ro := h.Ro; Console.WriteLine(ro[0] + ro.Length); "
        "var t := h.Tail(); Console.WriteLine(t[0]);",
        "2\n7\n8\n8\n9\n8\n");
}

// The array and string span views.
BEZEL_TEST(imported_builtin_head_10917,
           imported_array_and_string_span_views_are_usable_spec_2_8_2) {
    expectOutput10917(
        "var a := h.Items(); "
        "for var x in a do Console.WriteLine(x); end; "
        "var r := h.RoItems(); Console.WriteLine(r[1] + r.Length); "
        "var t := h.Text(); Console.WriteLine(t.Slice(1, 2).ToString()); "
        "Console.WriteLine(t.Length);",
        "5\n6\n8\nel\n5\n");
}

// An imported span passed back to an imported parameter was rejected, and a
// lambda typed from an imported function-type parameter returned 0.
BEZEL_TEST(imported_builtin_head_10917,
           imported_span_parameters_accept_spans_spec_2_8_2) {
    expectOutput10917(
        "var s := h.Get(); "
        "Console.WriteLine(h.Sum(s)); "
        "Console.WriteLine(H10917.Apply(lambda(v) => v.Length, s));",
        "15\n2\n");
}

// The compiler segfaulted on this program.
BEZEL_TEST(imported_builtin_head_10917,
           imported_json_options_result_compiles_spec_2_8_2) {
    expectOutput10917(
        "var o := H10917.Options(); "
        "Console.WriteLine(o.IndentWidth); Console.WriteLine(o.MaxDepth);",
        "3\n9\n");
}

// §4.14 / §4.15: a read-only span has no setter. The write was accepted and the
// statement dropped.
BEZEL_TEST(imported_builtin_head_10917,
           write_through_imported_read_only_span_is_rejected_spec_4_14) {
    auto r = run10917("var ro := h.Ro; ro[0] := 1;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(test::diagnosticMessageContains(
        r, "cannot assign through a read-only span indexer"));
}

// §14.1 control: a type parameter spelled like a built-in is still the type
// parameter. Red if the loader names every declaration-less reference.
BEZEL_TEST(imported_builtin_head_10917,
           imported_type_parameter_named_like_a_builtin_spec_14_1) {
    expectOutput10917(
        "using var b := new Box10917<string>(\"hi\"); "
        "var g := b.Get(); Console.WriteLine(g.Length); "
        "Console.WriteLine(b.V);",
        "2\nhi\n");
}

}  // namespace bezel::module
