// fix #10634 (stdlib §5 / §27.1.1 / §5.1 / §27.6, v0.363): the stdlib §5 LINQ
// operator's FUNCTION-TYPED argument — the callback — is judged against the
// operator's DECLARED formal for EVERY spelling: the LAMBDA LITERAL and the
// FORMED VALUE (a function-typed variable, a method reference).
//
// THE DEFECT. The §5 operators carry NO MethodDecl and NO MethodSymbol (the
// compiler provides them), so §22.5's `checkArgsAgainstParams` never ran for
// them and their DECLARED formals were never read. The #10572 arm added the
// PARAMETER slot for the LAMBDA LITERAL; the FORMED VALUE — a third spelling
// that reaches the same trampoline with the same wrong types — was left
// unjudged, so it reached codegen and crashed.
//
// MEASURED (issue #10634's repro, verbatim):
//
//   var a: Array<int> := [3, 1, 2];
//   var f: (string) -> bool := lambda(x: string) => x.Length > 0;
//   var b := a.Any(f);
//
// compiled with NO diagnostic (rc=0) and the program SEGFAULTED (rc=139) —
// the closure read the `int` element as a `string`. The USER-call twin
// REJECTS the same value: `Take(f: (int) -> bool)` called with `f` draws
// "the argument `f` to call to `Take` has a type that is not implicitly
// convertible to the target type (§5.1)".
//
// THE RULE. stdlib §5 declares `Any(predicate: (T) -> bool): bool` (and every
// other operator's callback the same way), and T is the receiver's element
// type. §27.1.1: "A function-typed value may be used where a different
// function type is expected under one narrow variance rule; everything else
// requires an exact match — and every rule below is slot-wise over equal
// parameter counts" — and its parameter bullet admits identity or a
// reference conversion at a class, interface or `string` slot ("Value-typed,
// record-typed, and primitive slots are invariant"). A `(string) -> bool`
// value therefore does not convert to a `(int) -> bool` target. The
// METHOD-REFERENCE spelling is judged by §27.6's FORMATION rule instead (the
// house check's own fresh-formation path): "forming a reference from a named
// method against a target type may bridge any §5.1 implicit conversion at a
// by-value slot" — so the reference is formed AT the §5 formal, and a callee
// whose own signature does not fit it is not formed at all.
//
// THE WORDING is the house's own: the SAME sentence the USER-call path draws
// for the same value — "the argument `predicate` to call to `Any` has a type
// that is not implicitly convertible to the target type (§5.1)" — with the
// stdlib §5 parameter name the diagnostic names (`predicate`, `selector`,
// `key`) and the operator's own name.
//
// THE ROWS. One per spelling and per element-type family, each pinned to the
// EXACT house sentence. Every row is RED on the base: the program compiled
// clean there (and the issue's repro SEGFAULTED), and it is GREEN with the
// fix — rejected at compile time, with a real source location.
//
// The issue's OWN repro is not repeated here — it is the codegen suite's row
// (tests/codegen/linq_funcvar_param_types_10634_test.cpp), which carries the
// ASan leg over the crashing program. The LAMBDA spelling's own sentence
// (§27.3) is not a row here either: the §5 path has always rejected it, so
// the row would be green on the base — it is left for the conformance corpus
// under `<scratch>/probes/corpus-candidates/`.
//
// The ADMITTING TWINS — the callbacks the §5 formals admit (the matching
// function-typed variable, the matching method reference, the built-in
// reference over `Array<string?>`) — are base-green controls, so they are NOT
// gtest rows: they are left for the conformance corpus under
// `<scratch>/probes/corpus-candidates/`, with the deciding sentences. The
// one thing a corpus case cannot express — the ASan/LSan leg over a loop —
// is carried by the codegen suite's boundary controls
// (tests/codegen/linq_funcvar_param_types_10634_test.cpp).

#include <string>

#include "support/aot_result_asserts.hpp"  // failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot — AOT + native exec oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

const bezel::Diagnostic* findDiag(const bezel::test::JitResult& r,
                                  const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(needle) != std::string::npos) return &d;
    return nullptr;
}

// §5.1's conversion sentence as the house check reports it for a call
// argument that does not convert to its formal's type, with the stdlib §5
// parameter name and the operator's own name — the sentence the USER-call
// path draws for the very same value.
std::string notConvertibleNeedle(const char* param, const char* op) {
    return std::string("the argument `") + param + "` to call to `" + op +
           "` has a type that is not implicitly convertible to the target type "
           "(§5.1)";
}

}  // namespace

// ---------------------------------------------------------------------------
// REJECT 1/5 — `Where` (stdlib §5: `public method Where(predicate: (T) ->
// bool): IEnumerable<T>;`) with a function-typed variable: the sibling family
// of the same slot.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_funcvar_param_types_10634,
           where_funcvar_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var f: (string) -> bool := lambda(x: string) => x.Length > 0;
    using var b := a.Where(f);
    Console.WriteLine($"{b.Count()}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, notConvertibleNeedle("predicate", "Where"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 2/5 — the METHOD-REFERENCE spelling of the same defect: a USER
// method reference is formed AT the §5 formal (§27.6), and a callee whose own
// signature does not fit that formal is not formed at all.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_funcvar_param_types_10634,
           any_user_method_reference_rejected_spec_27_6) {
    auto r = runAot(R"(module P;
public class Helper
  public static method IsStr(x: string): bool
    return x.Length > 1;
  end IsStr;
end Helper;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var b := a.Any(Helper.IsStr);
    Console.WriteLine($"{b}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, notConvertibleNeedle("predicate", "Any"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 3/5 — the BUILT-IN method reference spelling: `string.
// IsNullOrWhiteSpace` is declared over `string?` (stdlib §9.6), so it fits
// neither an `int` element nor a `string` one — it is formed at the §5 formal
// and the formation fails there.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_funcvar_param_types_10634,
           any_builtin_method_reference_rejected_spec_27_6) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var b := a.Any(string.IsNullOrWhiteSpace);
    Console.WriteLine($"{b}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, notConvertibleNeedle("predicate", "Any"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 4/5 — a GENERIC element type: over `Array<Array<int>>` the §5
// formal's parameter slot is `Array<int>`, and a `(int) -> bool` value does
// not convert to it (§27.1.1: a generic slot is invariant — the house's own
// relation reads every generic slot as invariant).
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_funcvar_param_types_10634,
           any_generic_element_funcvar_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<Array<int>> := [[3, 1, 2]];
    var f: (int) -> bool := lambda(x: int) => x > 1;
    var b := a.Any(f);
    Console.WriteLine($"{b}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, notConvertibleNeedle("predicate", "Any"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// ---------------------------------------------------------------------------
// REJECT 5/5 — the PARAMETER COUNT. §27.1.1: "every rule below is slot-wise
// over equal parameter counts: a value is never usable at a function type with
// a different number of parameter slots, whatever the slots' types". The §5
// path's LAMBDA spelling has always refused a wrong-arity callback (the
// house check's arity rule); the FORMED-VALUE spelling is now judged the same
// way, so the two spellings answer with ONE rule.
// ---------------------------------------------------------------------------
BEZEL_TEST(linq_funcvar_param_types_10634,
           any_funcvar_arity_rejected_spec_27_1_1) {
    auto r = runAot(R"(module P;
public class Program
  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var f: (int, int) -> bool := lambda(x: int, y: int) => x > 1;
    var b := a.Any(f);
    Console.WriteLine($"{b}");
    return 0;
  end Main;
end Program;
)");
    const auto* d = findDiag(r, notConvertibleNeedle("predicate", "Any"));
    BEZEL_EXPECT_TRUE(d != nullptr);
    if (!d) return;
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
