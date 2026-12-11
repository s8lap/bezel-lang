// Spec-derived regression tests for issue #6593 part (a) -- overload
// resolution graded a §7.4-narrowed read of a nullable binding at its
// DECLARED nullable type, so `F(x: T)` beside `F(x: T?)` on a narrowed `T?`
// argument selected `F(T?)`, or (for two generic candidates) was reported
// "ambiguous ... substituted signatures are identical".
//
// Spec (docs/Bezel_Language_Spec.md, §22.6 *The argument's static type*,
// v0.361): "The argument's static type is its type at the call: a read of a
// binding §7.4 has narrowed non-null is of its non-nullable type ... (a
// `ref` or `out` argument names the binding's declared location instead,
// §22.3) ... so a narrowed `d: Dog?` is exact at a `Dog` parameter and
// converts to an `Animal` or a `Dog?` one -- `L(Dog)` beside `L(Animal)`
// selects the first, and `F(x: T)` beside `F(x: T?)` on a narrowed `T?`
// argument selects `F(T)`." §14.5 phase 1: "a parameter type that is a bare
// type parameter X binds X to the argument's static type", so a narrowed
// `int?` read infers `T := int` for the candidate being ranked too.
//
// Each row prints the candidate the spec selects; every row ran the other
// candidate (or was rejected as ambiguous) before the fix.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {

void expectRuns(const std::string& p, const char* out) {
    auto r = runAotChecked(p);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string(out));
}

// `F.Pick(first)` returns 1, `F.Pick(second)` returns 2; `Run(n: <nt>)`
// prints `F.Pick(n)` under `if n <> null`.
std::string pickProg(const std::string& first, const std::string& second,
                     const std::string& nt, const std::string& arg) {
    return "module P;\n"
           "public class Dog public constructor() end constructor; end Dog;\n"
           "public class F\n"
           "  public static method Pick" + first + ": int return 1; end Pick;\n"
           "  public static method Pick" + second + ": int return 2; end Pick;\n"
           "end F;\n"
           "public class Program\n"
           "  public static method Run(n: " + nt + ")\n"
           "    if n <> null then Console.WriteLine(F.Pick(n)); end if;\n"
           "  end Run;\n"
           "  public static method Main() Run(" + arg + "); end Main;\n"
           "end Program;\n";
}

}  // namespace

// -- §22.6's own example with two GENERIC candidates: `Pick<T>(x: T)` infers
//    `T := int` (exact), `Pick<T>(x: T?)` infers `T := int` (`int?`
//    converts). Was "ambiguous call to `Pick`: the candidates' substituted
//    signatures are identical".
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           generic_pair_value_narrowed_selects_f_t_spec_22_6) {
    expectRuns(pickProg("<T>(x: T?)", "<T>(x: T)", "int?", "41"), "2\n");
}

// -- The same with a class carrier (`Dog?`). Was the ambiguity rejection.
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           generic_pair_class_narrowed_selects_f_t_spec_22_6) {
    expectRuns(pickProg("<T>(x: T?)", "<T>(x: T)", "Dog?", "new Dog()"),
               "2\n");
}

// -- Two NON-generic candidates, `Pick(int?)` / `Pick(int)`: the narrowed
//    read is exact at `int`. Was 1 (the `int?` overload).
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           nongeneric_value_pair_narrowed_selects_non_nullable_spec_22_6) {
    expectRuns(pickProg("(x: int?)", "(x: int)", "int?", "41"), "2\n");
}

// -- Generic `Pick<T>(x: T)` beside non-generic `Pick(x: int?)`: `T := int`
//    is exact, `int?` converts, so the generic candidate is unambiguously
//    better (the non-generic preference applies only to a tie). Was 2.
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           generic_exact_beats_nongeneric_nullable_spec_22_6) {
    expectRuns(pickProg("<T>(x: T)", "(x: int?)", "int?", "41"), "1\n");
}

// -- Two columns: `Pick(x: int?, y: int)` converts at column 0;
//    `Pick<T>(x: T, y: T)` infers `T := int` and is exact at both. Was 42
//    (the non-generic candidate).
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           two_column_generic_exact_everywhere_spec_22_6) {
    expectRuns(
        "module P;\n"
        "public class F\n"
        "  public static method Pick(x: int?, y: int): int return x! + y; "
        "end Pick;\n"
        "  public static method Pick<T>(x: T, y: T): int return 100; "
        "end Pick;\n"
        "end F;\n"
        "public class Program\n"
        "  public static method Run(n: int?)\n"
        "    if n <> null then Console.WriteLine(F.Pick(n, 2)); end if;\n"
        "  end Run;\n"
        "  public static method Main() Run(40); end Main;\n"
        "end Program;\n",
        "100\n");
}

// -- The selected candidate's RESULT: `Q<T>(x: T): T` (`T := int`) beside
//    `Q(x: int?): int?` (returns null). Was -1 (the null of `Q(int?)`).
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           selected_generic_result_is_the_argument_spec_22_6) {
    expectRuns(
        "module P;\n"
        "public class F\n"
        "  public static method Q<T>(x: T): T return x; end Q;\n"
        "  public static method Q(x: int?): int? return null; end Q;\n"
        "end F;\n"
        "public class Program\n"
        "  public static method Run(n: int?)\n"
        "    if n <> null then var r := F.Q(n); "
        "Console.WriteLine(r ?? -1); end if;\n"
        "  end Run;\n"
        "  public static method Main() Run(41); end Main;\n"
        "end Program;\n",
        "41\n");
}

// -- Narrowed and un-narrowed reads of one parameter at one overload set:
//    narrowed, `Q<T>` infers `T := int` and is exact (1); un-narrowed, it
//    infers `T := int?`, the rows coincide and the non-generic preference
//    picks `Q(int?, int)` (100). Was "100\n100\n".
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           narrowed_and_unnarrowed_reads_rank_differently_spec_22_6) {
    expectRuns(
        "module P;\n"
        "public class F\n"
        "  public static method Q<T>(x: T, y: int): int return 1; end Q;\n"
        "  public static method Q(x: int?, y: int): int return 100; end Q;\n"
        "end F;\n"
        "public class Program\n"
        "  public static method Run(n: int?)\n"
        "    if n <> null then Console.WriteLine(F.Q(n, 7)); end if;\n"
        "    Console.WriteLine(F.Q(n, 7));\n"
        "  end Run;\n"
        "  public static method Main() Run(41); end Main;\n"
        "end Program;\n",
        "1\n100\n");
}

// -- Constructors rank through the same grid: `Box(int)` beside
//    `Box(int?)`. Was "2\n2\n".
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           constructor_pair_narrowed_selects_non_nullable_spec_22_6) {
    expectRuns(
        "module P;\n"
        "public class Box\n"
        "  public Tag: int;\n"
        "  public constructor(x: int) Tag := 1; end constructor;\n"
        "  public constructor(x: int?) Tag := 2; end constructor;\n"
        "end Box;\n"
        "public class Program\n"
        "  public static method Run(n: int?)\n"
        "    var a := new Box(n); Console.WriteLine(a.Tag);\n"
        "    if n <> null then var b := new Box(n); "
        "Console.WriteLine(b.Tag); end if;\n"
        "  end Run;\n"
        "  public static method Main() Run(41); end Main;\n"
        "end Program;\n",
        "2\n1\n");
}

// -- CONTROL (green on the base; red under the plausible wrong fix that
//    infers `T := int` for the ranked candidate WITHOUT grading the
//    argument at its static type, which printed 107): with a lambda
//    argument the call reaches the Undecidable arm, whose graders must read
//    the narrowed static type too. `Q<T>` (`T := int`) is exact at column 0.
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           control_lambda_argument_generic_exact_spec_22_6) {
    expectRuns(
        "module P;\n"
        "public class F\n"
        "  public static method Q<T>(x: T, f: (T) -> int): int "
        "return f(x); end Q;\n"
        "  public static method Q(x: int?, f: (int?) -> int): int "
        "return f(x) + 100; end Q;\n"
        "end F;\n"
        "public class Program\n"
        "  public static method Run(n: int?)\n"
        "    if n <> null then Console.WriteLine(F.Q(n, lambda(v) => 7)); "
        "end if;\n"
        "  end Run;\n"
        "  public static method Main() Run(41); end Main;\n"
        "end Program;\n",
        "7\n");
}

// -- CONTROL (same wrong fix, which printed 100): the class-carrier twin.
BEZEL_TEST(sema_overload_narrowed_arg_static_type_6593,
           control_lambda_argument_class_generic_exact_spec_22_6) {
    expectRuns(
        "module P;\n"
        "public class Dog public constructor() end constructor; end Dog;\n"
        "public class F\n"
        "  public static method Q<T>(x: T, f: (T) -> int): int "
        "return f(x); end Q;\n"
        "  public static method Q(x: Dog?, f: (Dog?) -> int): int "
        "return 100; end Q;\n"
        "end F;\n"
        "public class Program\n"
        "  public static method Run(n: Dog?)\n"
        "    if n <> null then Console.WriteLine(F.Q(n, lambda(v) => 7)); "
        "end if;\n"
        "  end Run;\n"
        "  public static method Main() Run(new Dog()); end Main;\n"
        "end Program;\n",
        "7\n");
}
