// Codegen — a §27.6 METHOD REFERENCE to a GENERIC method whose declared result
// is its bare type parameter (`Id<T>(p: T): T`, `Id<T>(p: T?): T?`), called
// through a function value at `T = string`, released its result twice:
// "refcount over-release (string)". Issue #9721.
//
// Spec: §27.6 (a method reference forms the method at the type arguments it
// names, "the same way" a call does), §14.1 (the body's types are the
// instantiation's), §28.9 (a runtime-managed value is released exactly once).
// Spec revision v0.360.
//
// THE DEFECT. Every call through a function value whose result is `string` /
// `string?` releases that result as a +1 (isPlusOneStringProducer's
// closure-call arm, #2196; inside a generic, the #9007 / #9120 substitution
// through mintedBareTypeParamResult). A lambda body mints that +1, and a
// NON-generic method's own `return` mints it (#2196), so the non-generic
// thunk inherits it. A generic method that DECLARES a bare `T` / `T?` result
// mints nothing in its body — the DIRECT call mints at its own call site
// (#5300 / #5301) — so the generic-method thunk handed back a +0 and the
// caller dropped it twice. The fix mints the +1 in the thunk, with the SAME
// predicate the closure-call site reads.
//
// Every row loops 200 times over a RUNTIME-built string (a folded literal is
// an RC sentinel whose release is a no-op and would hide the over-release),
// and runs on the ASan/LSan leg of `runAotChecked`. Each row is RED on r30-c1
// @ 6cc8f04a3 (the process aborts with exit 134, or ASan reports a
// heap-use-after-free) and GREEN with the fix.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion on the sanitizer leg (a toolchain SKIP fails
// the row instead of passing it silently), exited 0 with the exact expected
// output, and neither AddressSanitizer nor LeakSanitizer fired.
void expectClean(const char* src, const std::string& out) {
    JitResult r = runAotChecked(src);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("over-release") == std::string::npos);
}

// (a) The issue's own repro: `Id<T>(p: T?): T?` referenced as
// `Program.Id<string>` outside any generic, called through a
// `(string?) -> string?` local.
const char* kIssueRepro =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T?): T?\n"
    "    return p;\n"
    "  end Id;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      var f: (string?) -> string? := Program.Id<string>;\n"
    "      var r := f(s);\n"
    "      if r <> null then t := t + 1; end;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (b) The issue's `T` twin inside a generic: `Program.Id<T>` formed in
// `Use<T>(p: T)` at `Use<string>`.
const char* kInGenericT =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T): T\n"
    "    return p;\n"
    "  end Id;\n"
    "  public static method Use<T>(p: T): int\n"
    "    var f: (T) -> T := Program.Id<T>;\n"
    "    var r := f(p);\n"
    "    if r <> null then return 1; end;\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      t := t + Program.Use<string>(s);\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (c) The `T?` spelling inside a generic — the shape fix #9120 moved onto the
// minted verdict at its call site.
const char* kInGenericTq =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T?): T?\n"
    "    return p;\n"
    "  end Id;\n"
    "  public static method Use<T>(p: T?): int\n"
    "    var f: (T?) -> T? := Program.Id<T>;\n"
    "    var r := f(p);\n"
    "    if r <> null then return 1; end;\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      t := t + Program.Use<string>(s);\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (d) An EXPRESSION-bodied generic method (`=> p`), whose inlined body yields
// the raw parameter.
const char* kExprBody =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T): T => p;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      var f: (string) -> string := Program.Id<string>;\n"
    "      var r := f(s);\n"
    "      t := t + r.Length - s.Length + 1;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (e) The reference PASSED AS AN ARGUMENT and called inside the callee
// (on the base: an ASan heap-use-after-free of the caller's `s`).
const char* kPassedAsArg =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T): T\n"
    "    return p;\n"
    "  end Id;\n"
    "  public static method Apply(f: (string) -> string, s: string): int\n"
    "    var r := f(s);\n"
    "    return r.Length;\n"
    "  end Apply;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      t := t + Program.Apply(Program.Id<string>, s) - s.Length + 1;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (f) The reference RETURNED from a generic method (`Make<T>(): (T) -> T`)
// and called by the caller at `string`.
const char* kReturnedFromGeneric =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T): T\n"
    "    return p;\n"
    "  end Id;\n"
    "  public static method Make<T>(): (T) -> T\n"
    "    return Program.Id<T>;\n"
    "  end Make;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      var f := Program.Make<string>();\n"
    "      var r := f(s);\n"
    "      t := t + r.Length - s.Length + 1;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (g) A BOUND reference to a generic INSTANCE method (`h.Id<string>`).
const char* kInstanceMethod =
    "module P; import System;\n"
    "public class Holder\n"
    "  public K: int;\n"
    "  public constructor(k: int)\n"
    "    this.K := k;\n"
    "  end constructor;\n"
    "  public method Id<T>(p: T?): T?\n"
    "    return p;\n"
    "  end Id;\n"
    "end Holder;\n"
    "public class Program\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    var h := new Holder(1);\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      var f: (string?) -> string? := h.Id<string>;\n"
    "      var r := f(s);\n"
    "      if r <> null then t := t + 1; end;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (h) One generic, FOUR instantiations side by side: the reference formed in
// `Use<T>` at `string`, `string?`, a class and `int?` (the thunk is cached per
// instantiation, so the `string` mint must not reach the class / value
// thunks), plus the DIRECT call `Program.Id<string>(s)` of the same
// BLOCK-bodied method, whose call-site mint is unchanged.
const char* kMixedInstantiations =
    "module P; import System;\n"
    "public class Box\n"
    "  public N: int;\n"
    "  public constructor(n: int)\n"
    "    this.N := n;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T): T\n"
    "    var y: T := p;\n"
    "    return y;\n"
    "  end Id;\n"
    "  public static method Use<T>(p: T): int\n"
    "    var f: (T) -> T := Program.Id<T>;\n"
    "    var r := f(p);\n"
    "    if r <> null then return 1; end;\n"
    "    return 0;\n"
    "  end Use;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      t := t + Program.Use<string>(s);\n"
    "      t := t + Program.Use<string?>(s);\n"
    "      t := t + Program.Use<Box>(new Box(j));\n"
    "      t := t + Program.Use<int?>(j);\n"
    "      var d := Program.Id<string>(s);\n"
    "      t := t + d.Length - s.Length;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// (i) The consumer spellings over both nullable bindings: `Program.Id<string>`
// and `Program.Id<string?>` read through `??`, a `null` argument, a literal
// argument, and a value-type `Program.Id<int>` beside them (a tagged carrier,
// no mint).
const char* kConsumerShapes =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T?): T?\n"
    "    return p;\n"
    "  end Id;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      var f: (string?) -> string? := Program.Id<string>;\n"
    "      var g: (string?) -> string? := Program.Id<string?>;\n"
    "      t := t + (g(s) ?? \"none\").Length - s.Length;\n"
    "      t := t + (f(s) ?? \"none\").Length - s.Length;\n"
    "      var q := f(null);\n"
    "      if q = null then t := t + 1; end;\n"
    "      var w := g(\"lit\");\n"
    "      if w <> null then t := t + w.Length - 2; end;\n"
    "      var n: (int?) -> int? := Program.Id<int>;\n"
    "      t := t + (n(j) ?? 0) - j;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// CONTROL — the generic reference at a CLASS binding (§28.9: classes are not
// reference-counted; the caller borrows the result) takes no mint.
const char* kControlClass =
    "module P; import System;\n"
    "public class Box\n"
    "  public N: int;\n"
    "  public constructor(n: int)\n"
    "    this.N := n;\n"
    "  end constructor;\n"
    "end Box;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T): T\n"
    "    return p;\n"
    "  end Id;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var b := new Box(j);\n"
    "      var f: (Box) -> Box := Program.Id<Box>;\n"
    "      var r := f(b);\n"
    "      t := t + r.N - j + 1;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// CONTROL — a LAMBDA wrapping the same DIRECT generic call: the call site
// mints (#5300 / #5301) and the lambda transfers; this path is not touched.
const char* kControlLambdaWrapper =
    "module P; import System;\n"
    "public class Program\n"
    "  public static method Id<T>(p: T?): T?\n"
    "    return p;\n"
    "  end Id;\n"
    "  public static method Run(): int\n"
    "    var t := 0;\n"
    "    for var j in 0..<200 do\n"
    "      var s := \"v\" + j.ToString();\n"
    "      var f: (string?) -> string? :=\n"
    "        lambda(x: string?): string? => Program.Id<string>(x);\n"
    "      var r := f(s);\n"
    "      if r <> null then t := t + 1; end;\n"
    "    end;\n"
    "    return t;\n"
    "  end Run;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(Program.Run());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           issue_repro_outside_generic_releases_once_spec_27_6) {
    expectClean(kIssueRepro, "200\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           in_generic_t_spelling_releases_once_spec_14_1) {
    expectClean(kInGenericT, "200\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           in_generic_nullable_t_spelling_releases_once_spec_14_1) {
    expectClean(kInGenericTq, "200\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           expression_bodied_method_releases_once_spec_27_6) {
    expectClean(kExprBody, "200\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           reference_passed_as_argument_releases_once_spec_28_9) {
    expectClean(kPassedAsArg, "200\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           reference_returned_from_generic_releases_once_spec_14_1) {
    expectClean(kReturnedFromGeneric, "200\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           bound_instance_method_reference_releases_once_spec_27_6) {
    expectClean(kInstanceMethod, "200\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           mixed_instantiations_mint_only_at_string_spec_28_9) {
    expectClean(kMixedInstantiations, "800\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           consumer_shapes_over_both_nullable_bindings_spec_28_9) {
    expectClean(kConsumerShapes, "400\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           control_class_binding_takes_no_mint_spec_28_9) {
    expectClean(kControlClass, "200\n");
}

BEZEL_TEST(ownership_generic_method_ref_bare_type_param_result_9721,
           control_lambda_wrapping_direct_call_unchanged_spec_27_5) {
    expectClean(kControlLambdaWrapper, "200\n");
}
