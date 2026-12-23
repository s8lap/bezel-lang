// fix #6983 (stdlib §4.19, spec §28.3 / §27.1, v0.340): `FrozenArray<string>
// .From(f())` where `f` is a FUNCTION VALUE. #6967 read freshness from a
// resolved MethodSymbol; a call through a function value kept the "fresh
// rvalue" reading, so `From` freed the borrow `f` returned and the holder freed
// it again (heap-use-after-free). Freshness of such a call is now read from the
// callee's function type: an `owned` return slot (`() -> owned T`) is fresh;
// a lambda literal bound by `const` is judged by its expression body (sema
// leaves funcReturnOwned unset on a lambda literal's own type); any other plain
// function value returns a borrow.
//
// Every row loops 100x on `runAotChecked` and asserts exact stdout.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string repeatLine(const std::string& line, int n) {
    std::string s;
    for (int i = 0; i < n; ++i) s += line + "\n";
    return s;
}

void expectClean(const JitResult& r, const std::string& expectedStdout) {
    if (!r.ran) {
        for (const auto& d : r.diagnostics.diagnostics())
            std::cout << "  diag: " << d.message << "\n";
    }
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expectedStdout);
}

constexpr const char* kLib =
    "public class Prov\n"
    "  public owned Xs: Array<string>;\n"
    "  public constructor() Xs := new Array<string>(); Xs.Add(\"f\" + \"1\"); "
    "Xs.Add(\"f\" + \"2\"); end constructor;\n"
    "end Prov;\n"
    "public class M\n"
    "  public static method MkArr(): owned Array<string>\n"
    "    var a := new Array<string>(); a.Add(\"a\" + \"x\"); a.Add(\"b\" + \"y\"); "
    "a.Add(\"c\" + \"z\");\n"
    "    return a;\n"
    "  end MkArr;\n"
    "end M;\n"
    "public class U\n"
    "  public static method Run(f: () -> Array<string>): owned FrozenArray<string>\n"
    "    return FrozenArray<string>.From(f());\n"
    "  end Run;\n"
    "  public static method RunOwned(f: () -> owned Array<string>): owned "
    "FrozenArray<string>\n"
    "    return FrozenArray<string>.From(f());\n"
    "  end RunOwned;\n"
    "end U;\n";

std::string program(const std::string& body) {
    return std::string("module Loc;\n") + kLib +
           "class C\n"
           "  public static method Main(): int\n"
           "    var i := 0;\n"
           "    while i < 100 do\n"
           "      " + body + "\n"
           "      i += 1;\n"
           "    end;\n"
           "    return 0;\n"
           "  end Main;\n"
           "end C;\n";
}

}  // namespace

// Row 1 — the issue's repro: a lambda returning a borrow, bound by `const`.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           borrow_returning_lambda_local_spec_28_3) {
    expectClean(runAotChecked(program(
        "using var h := new Prov(); const f := lambda() => h.Xs; "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {x[1]} {h.Xs[1]}\");")),
        repeatLine("2 f2 f2", 100));
}

// Row 2 — the issue's repro: a plain `() -> Array<string>` parameter.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           borrow_returning_function_parameter_spec_28_3) {
    expectClean(runAotChecked(program(
        "using var h := new Prov(); using var x := U.Run(lambda() => h.Xs); "
        "Console.WriteLine($\"{x.Length} {x[1]} {h.Xs[1]}\");")),
        repeatLine("2 f2 f2", 100));
}

// Row 3 — control: a lambda whose body is an owned producer stays fresh (LSan).
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           owned_returning_lambda_local_stays_fresh_spec_28_3) {
    expectClean(runAotChecked(program(
        "const f := lambda() => M.MkArr(); "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {x[1]}\");")),
        repeatLine("3 by", 100));
}

// Row 4 — control: a `() -> owned Array<string>` parameter stays fresh (LSan).
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           owned_function_type_parameter_stays_fresh_spec_27_1) {
    expectClean(runAotChecked(program(
        "using var x := U.RunOwned(lambda() => M.MkArr()); "
        "Console.WriteLine($\"{x.Length} {x[1]}\");")),
        repeatLine("3 by", 100));
}

// Review rows (the #6983 review of 16481d33): a lambda literal bound to a
// local is judged by its BODY, for `var` as well as `const`, expression body or
// block body; a `var` written after its declaration is a borrow.

// Row 5 — `var f := lambda() => <owned producer>` (the idiomatic spelling).
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           var_lambda_expression_body_owned_stays_fresh_spec_28_3) {
    expectClean(runAotChecked(program(
        "var f := lambda() => M.MkArr(); "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {x[1]}\");")),
        repeatLine("3 by", 100));
}

// Row 6 — `const f := lambda() => do return <owned producer>; end`.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           const_lambda_block_body_owned_stays_fresh_spec_28_3) {
    expectClean(runAotChecked(program(
        "const f := lambda() => do return M.MkArr(); end; "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {x[1]}\");")),
        repeatLine("3 by", 100));
}

// Row 7 — block body returning an owned local.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           var_lambda_block_body_returning_owned_local_stays_fresh_spec_28_3) {
    expectClean(runAotChecked(program(
        "var f := lambda() => do var a := M.MkArr(); return a; end; "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length}\");")),
        repeatLine("3", 100));
}

// Row 8 — a block body that returns a borrow is a borrow.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           var_lambda_block_body_returning_borrow_spec_28_3) {
    expectClean(runAotChecked(program(
        "using var h := new Prov(); var f := lambda() => do return h.Xs; end; "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {h.Xs[1]}\");")),
        repeatLine("2 f2", 100));
}

// Row 9 — #6710 flip: `f` is inferred `() -> owned Array<string>` from its
// first lambda, so a lambda that lends `h.Xs` does not fit the slot
// (§27.1.1, §28.3.5 row 1: "a borrow is rejected"). The row ran while the
// inferred slot of a built-in class lost its `owned`.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           reassigned_var_lambda_ending_borrow_is_rejected_spec_28_3_5) {
    const JitResult r = runAotChecked(program(
        "using var h := new Prov(); var f := lambda() => M.MkArr(); "
        "f := lambda() => h.Xs; "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {h.Xs[1]}\");"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "a borrow cannot be returned as an `owned` value: the lambda"));
}

// Row 10 — review of d467bd53: a block-body lambda returning a CAPTURED outer
// owned local returns a borrow of that local; the outer scope still owns it.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           var_lambda_block_body_returning_captured_owned_local_is_borrow_spec_28_3) {
    expectClean(runAotChecked(program(
        "var g := M.MkArr(); var f := lambda() => do return g; end; "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {g[1]}\");")),
        repeatLine("3 by", 100));
}

// §21.1 rows (v0.340, the #3591 LOCALDECL-only walker ratchet on
// returnValueFresh): a `const` local never holds an owned production (§21.1
// *Runtime const locals*), so a block-body lambda returning one returns a
// borrow and FrozenArray.From must copy, not take, its storage. These pin the
// const arm's borrow verdict. They pass on the pre-change code too: the arm
// makes an implicit fall-through explicit and changes no conforming program.

// Row 11 — the lambda returns a `const` borrow of a captured holder's field.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           block_body_returning_const_borrow_local_is_borrow_spec_21_1) {
    expectClean(runAotChecked(program(
        "using var h := new Prov(); "
        "var f := lambda() => do const b := h.Xs; return b; end; "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {x[1]} {h.Xs[1]}\");")),
        repeatLine("2 f2 f2", 100));
}

// Row 12 — the lambda returns a `const` alias of a CAPTURED outer owned local;
// the outer scope still owns and disposes it.
BEZEL_TEST(frozen_array_from_function_value_source_6983,
           block_body_returning_const_alias_of_captured_owned_is_borrow_spec_21_1) {
    expectClean(runAotChecked(program(
        "var g := M.MkArr(); "
        "var f := lambda() => do const b := g; return b; end; "
        "using var x := FrozenArray<string>.From(f()); "
        "Console.WriteLine($\"{x.Length} {g[1]}\");")),
        repeatLine("3 by", 100));
}
