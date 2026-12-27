// fix #10654 (§22.6 *Lambda-literal arguments* / §22.7 / §12.9 / §27.3,
// v0.361): a lambda body of a USER generic INSTANTIATION (`Box<int>`) picked
// the first-declared UNIT constructor over the matching value constructor.
//
// §22.6 (v0.363), verbatim:
//
//   "for a procedure slot (`-> ()`), §27.3's value/procedure classification
//    decides instead — an expression-bodied lambda whose body is not of type
//    `()` is applicable at a procedure slot (`-> ()`) as §27.3's
//    result-discarding procedure lambda and ranks converting there, while a
//    unit-typed body or a `: ()` ascription is exact and a block-bodied
//    lambda that returns a value is inapplicable ...
//    The candidate is exact at the position when the inferred return type
//    equals the return slot after type-argument substitution, and converting
//    otherwise"
//
// and §22.7: constructor overloading follows the same resolution rules.
//
// THE DEFECT. The §22.6 grid's type-pair gate (`gradeLambdaLiteralCell`'s
// `judgeable`) admitted a primitive, the unit type, and a Named ref carrying a
// `declaration` and NO type arguments — so a USER generic INSTANTIATION was
// UNDECIDABLE at the lambda's return position. An undecided cell leaves the
// whole resolution `Undecidable`, nothing is published for codegen, and
// codegen's `ctorForArgs` proxy lowers the FIRST DECLARED candidate — the
// procedure member `K(f: () -> ())` — even though §22.6 ranks the value member
// `K(f: () -> Box<int>)` EXACT there and the procedure member only CONVERTING.
//
// MEASURED on the base (`r30-c1` @ a6ce46076): the issue's own repro printed
// `B` (the procedure member) where §22.6 requires `A`.
//
// THE PAIR IS DECIDABLE. `Resolver::typeRefEqualImpl` compares a Named pair by
// its `declaration` POINTER and then by its TYPE ARGUMENTS, so two `Box<int>`
// refs are ONE type and `Box<int>` and `Box<string>` are two. The gate was the
// conservative half of the rule, not the comparison.
//
// WHY EVERY ROW LOOPS 200 TIMES AND WHY THERE IS A LEAK ORACLE. The selection
// is a compile-time decision, but each iteration still constructs the class
// and materialises the lambda's closure cell, so the row exercises the
// allocation path 201 times and the sanitizer gets 201 chances to see a
// use-after-free or a leak (CLAUDE.md, *Test and oracle rules*: "one-shot leak
// repros (loop 50–500×)"). The leak assertion is the house `assertNoLeak`
// shape, which is live whenever the row runs under the sanitizer.
//
// WHY THE ORACLE IS stdout AND NOT AN EXIT CODE. The subject is WHICH member
// of the overload set was selected; both selections exit 0. Each row PRINTS
// the selected member's marker.
//
// EVERY ROW HERE IS RED ON THE BASE. The base picks the procedure member in
// the unit-first order, so the row's expectation fails there. No row in this
// file is green on the base, so none of them is a boundary control; the
// base-green controls live in the lane's probe directory under
// `corpus-candidates/`.

#include <iostream>
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

// The overload set under test: the PROCEDURE member `K(f: () -> ())` and the
// VALUE member `K(f: () -> <valueSlot>)`. The member records which one ran,
// so the row observes the SELECTION and not the constructor's own effect.
//
// BOTH DECLARATION ORDERS are available; the base's verdict was decided by
// declaration order — the procedure member won whenever it was declared first.
std::string ctorOverload(const std::string& valueSlot,
                         const std::string& unitMarker,
                         const std::string& valueMarker, bool unitFirst) {
    const std::string unit = "  public constructor(f: () -> ()) picked := \"" +
                             unitMarker + "\"; end;\n";
    const std::string value =
        "  public constructor(f: () -> " + valueSlot + ") picked := \"" +
        valueMarker + "\"; end;\n";
    return "public class K\n"
           "  public picked: string;\n" +
           (unitFirst ? unit + value : value + unit) + "end;\n";
}

// The USER generic class the lambda's body produces. It is declared in the
// SAME module as the call site here; the imported twin is below.
const char* kBoxDecl =
    "public class Box<T>\n"
    "  public constructor(v: T) end;\n"
    "end;\n";

// The issue's program, with the 201 constructions the row needs: the one whose
// marker is printed, plus the 200 the loop makes for the sanitizer.
std::string ctorProgram(const std::string& valueSlot,
                        const std::string& body,
                        const std::string& unitMarker,
                        const std::string& valueMarker, bool unitFirst) {
    return "module T;\n" + std::string(kBoxDecl) +
           ctorOverload(valueSlot, unitMarker, valueMarker, unitFirst) +
           "public static class Program\n"
           "  public static method Main(args: Array<string>): int\n"
           "    using var k := new K(" + body + ");\n"
           "    for var i in 0..<200 do\n"
           "      using var kk := new K(" + body + ");\n"
           "    end for;\n"
           "    Console.WriteLine(k.picked);\n"
           "    return 0;\n"
           "  end;\n"
           "end;\n";
}

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, it exited with the program's own
// exit code, and it printed exactly the expected line.
void expectPrinted(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocs, 0ull);
    BEZEL_EXPECT_EQ(leakedBytes, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

void expectClean(const JitResult& r, const std::string& out) {
    expectPrinted(r, out);
    assertNoLeak(r);
}

// The IMPORTED twin (§2.8.3 rule 4 — "the program types the same way
// whichever artifact declared the type"). The generic class lives in another
// module; the call site imports it.
const char* kLibBox =
    "module Lib;\n"
    "public class Box<T>\n"
    "  public constructor(v: T) end;\n"
    "end;\n";

JitResult runImported(const std::string& body) {
    const std::string app =
        "module App; import System; import Lib;\n"
        "public class K\n"
        "  public picked: string;\n"
        "  public constructor(f: () -> ()) picked := \"unit\"; end;\n"
        "  public constructor(f: () -> owned Lib.Box<int>) picked := \"value\"; end;\n"
        "end;\n"
        "public static class Program\n"
        "  public static method Main(args: Array<string>): int\n"
        "    using var k := new K(" + body + ");\n"
        "    for var i in 0..<200 do\n"
        "      using var kk := new K(" + body + ");\n"
        "    end for;\n"
        "    Console.WriteLine(k.picked);\n"
        "    return 0;\n"
        "  end;\n"
        "end;\n";
    return runAotModules({ModuleSource{"Lib", kLibBox},
                          ModuleSource{"App", app}},
                         "App");
}

}  // namespace

// ── THE ISSUE'S OWN REPRO ────────────────────────────────────────────────────
// §22.6: the value member `K(f: () -> Box<int>)` is EXACT at a `Box<int>`-bodied
// lambda, the procedure member `K(f: () -> ())` only CONVERTS there, so the
// VALUE member is the one that must be selected.
//
// The value member's slot is spelled plain here, and the lambda returns a fresh
// value. §36.6 (v0.377) refuses that at a slot of a concrete class: a call through
// it lends, so nobody would dispose the `Box`. With the procedure member first the
// refusal also shows the selection: that member discards the value and has no such slot.
// The `owned` row below runs the program in both orders.
BEZEL_TEST(constructor_overload_user_generic_lambda_body_10654,
           user_generic_body_at_a_plain_slot_is_refused_in_both_orders_spec_36_6) {
    for (const bool unitFirst : {false, true}) {
        const JitResult r = runAot(ctorProgram(
            "Box<int>", "lambda() => new Box<int>(1)", "unit", "value", unitFirst));
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
            r, "a lambda body's return path produces a fresh owned value (`Box`)"));
    }
}

// The same overload set with the return slot spelled `owned` — the §28.3-legal
// spelling for a slot whose body produces a fresh owned value (the stdlib
// §4.14 convention `fn: (int) -> owned T`). With it, the program is a LEGAL
// program in BOTH declaration orders, so §22.6's ranking can be observed in
// both: the value member wins in each.
//
// RED on the base: in the unit-first order the base picked the procedure
// member (it printed `unit`).
BEZEL_TEST(constructor_overload_user_generic_lambda_body_10654,
           user_generic_body_selects_value_constructor_both_orders_spec_22_6) {
    for (int unitFirst = 0; unitFirst < 2; ++unitFirst) {
        const JitResult r = runAot(ctorProgram(
            "owned Box<int>", "lambda() => new Box<int>(1)", "unit", "value",
            unitFirst != 0));
        expectClean(r, std::string("value\n"));
    }
}

// The IMPORTED twin (§2.8.3 rule 4): the generic class is declared in
// another module and the call site imports it. The imported `Box<int>` is the
// same type as the local one, so §22.6's ranking must reach the same verdict.
//
// RED on the base: the base picked the procedure member (it printed `unit`).
BEZEL_TEST(constructor_overload_user_generic_lambda_body_10654,
           imported_user_generic_body_selects_value_constructor_spec_22_6) {
    const JitResult r = runImported("lambda() => new Lib.Box<int>(1)");
    expectClean(r, std::string("value\n"));
}

// §22.6's APPLICABILITY at the value slot. A body that is NOT a `Box<int>`
// does not convert to one (§5.1 admits no conversion between two
// instantiations of an invariant head — §12.9), so the value member is
// INAPPLICABLE there and the procedure member — which the body CONVERTS to —
// is the one that must be selected.
//
// RED on the base: the base's grid was undecided and its `ctorForArgs` proxy
// lowered the FIRST DECLARED candidate — here the value member — so the
// lambda was lowered with an `int` body against a `Box<int>` return slot and
// the backend emitted MALFORMED IR ("Function return type does not match
// operand type of return inst!"), which the driver reported as a codegen
// error.
BEZEL_TEST(constructor_overload_user_generic_lambda_body_10654,
           non_box_body_at_user_generic_value_slot_is_inapplicable_spec_22_6) {
    const JitResult r = runAot(ctorProgram(
        "Box<int>", "lambda() => 42", "unit", "value", /*unitFirst=*/false));
    expectClean(r, std::string("unit\n"));
}

// §12.9: two DIFFERENT instantiations of one INVARIANT head are two types.
// The body produces a `Box<string>`, so the `Box<string>` member is EXACT at
// it and the `Box<int>` member is INAPPLICABLE (§5.1 admits no conversion
// between them).
//
// RED on the base: the base's grid was undecided and its proxy lowered the
// FIRST DECLARED candidate — the `Box<int>` member (it printed `int`).
BEZEL_TEST(constructor_overload_user_generic_lambda_body_10654,
           different_instantiations_are_different_types_spec_12_9) {
    const std::string program =
        "module T;\n" + std::string(kBoxDecl) +
        "public class K\n"
        "  public picked: string;\n"
        "  public constructor(f: () -> owned Box<int>) picked := \"int\"; end;\n"
        "  public constructor(f: () -> owned Box<string>) picked := \"string\"; end;\n"
        "end;\n"
        "public static class Program\n"
        "  public static method Main(args: Array<string>): int\n"
        "    using var k := new K(lambda() => new Box<string>(\"s\"));\n"
        "    for var i in 0..<200 do\n"
        "      using var kk := new K(lambda() => new Box<string>(\"s\"));\n"
        "    end for;\n"
        "    Console.WriteLine(k.picked);\n"
        "    return 0;\n"
        "  end;\n"
        "end;\n";
    const JitResult r = runAot(program);
    expectClean(r, std::string("string\n"));
}

// The same §12.9 rule at a NULLABLE slot — the case the ordinary grid's
// `differentInvariantInstantiations` guard exists for. `Box<int>` does not
// convert to `Box<string>?`: §5.1's nullable row lifts a type to ITSELF, and
// §12.9 keeps the two instantiations apart.
//
// RED on the base: the base's grid was undecided and its proxy lowered the
// FIRST DECLARED candidate — the `Box<string>?` member (it printed `string`).
BEZEL_TEST(constructor_overload_user_generic_lambda_body_10654,
           nullable_slot_rejects_a_different_instantiation_spec_12_9) {
    const std::string program =
        "module T;\n" + std::string(kBoxDecl) +
        "public class K\n"
        "  public picked: string;\n"
        "  public constructor(f: () -> Box<string>?) picked := \"string\"; end;\n"
        "  public constructor(f: () -> Box<int>?) picked := \"int\"; end;\n"
        "end;\n"
        "public static class Program\n"
        "  public static method Main(args: Array<string>): int\n"
        "    using var b := new Box<int>(1);\n"
        "    using var k := new K(lambda() => b);\n"
        "    for var i in 0..<200 do\n"
        "      using var kk := new K(lambda() => b);\n"
        "    end for;\n"
        "    Console.WriteLine(k.picked);\n"
        "    return 0;\n"
        "  end;\n"
        "end;\n";
    const JitResult r = runAot(program);
    expectClean(r, std::string("int\n"));
}
