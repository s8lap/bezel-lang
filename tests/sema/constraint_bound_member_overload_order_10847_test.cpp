// fix #10847 (§11.2, §14.2, v0.366): a member called through a constrained
// type parameter is the bound's member, and the class member that implements
// it is the one that MATCHES it by §11.2: an instance member of the same name,
// parameter count, number of type parameters, parameter modifiers and types
// under the interface's substitution, judged at the declaration of the class.
// An overload the class declares beside it is not the bound's member.
//
// Before the fix the call took the first declaration of the name, so an
// overload declared before the matching member was called in its place, or the
// call was refused, or the emitted IR was malformed.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// A class `MyList` that lists `ICollection<int>` and declares `overload`
// before every member of that interface, and a generic class that runs `body`
// on a field `_t` of its type parameter.
std::string program(const std::string& overload, const std::string& body) {
    return "module M10847; import System; import System.Collections; "
           "public class MyList: ICollection<int> " +
           overload +
           " public pure property Count: int => 0; "
           "public property IsReadOnly: bool => false; "
           "public method Add(item: int) Console.WriteLine($\"match {item}\"); "
           "end Add; "
           "public method Clear() end Clear; "
           "public method Contains(item: int): bool => item = 3; "
           "public method Remove(item: int): bool => false; "
           "public method GetEnumerator(): owned IEnumerator<int> "
           "=> _items.GetEnumerator(); "
           "private _items: Array<int> := [4, 5]; "
           "end MyList; "
           "public class Repo<T> where T: ICollection<int> "
           "private _t: T; "
           "public constructor(t: T) _t := t; end constructor; "
           "public method Go() " +
           body +
           " end Go; end Repo; "
           "public class Program public static method Main(): int "
           "using var l: MyList := new MyList(); "
           "using var r: Repo<MyList> := new Repo<MyList>(l); "
           "r.Go(); return 0; end Main; end Program;";
}

void expectPrints(const std::string& overload, const std::string& body,
                  const std::string& out) {
    const JitResult r = runAot(program(overload, body));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// The issue's repro: the overload differs in its parameter count.
BEZEL_TEST(constraint_bound_member_overload_order_10847,
           an_overload_of_another_arity_is_not_the_bounds_member_spec_11_2) {
    expectPrints("public method Add(item: int, times: int) "
                 "Console.WriteLine(\"other\"); end Add;",
                 "_t.Add(7);", "match 7\n");
}

// The overload differs in its parameter type only.
BEZEL_TEST(constraint_bound_member_overload_order_10847,
           an_overload_of_another_parameter_type_is_not_the_bounds_member_spec_11_2) {
    expectPrints("public method Add(item: string) "
                 "Console.WriteLine(\"other\"); end Add;",
                 "_t.Add(7);", "match 7\n");
    expectPrints("public method Add(item: long) "
                 "Console.WriteLine(\"other\"); end Add;",
                 "_t.Add(7);", "match 7\n");
    expectPrints("public method Contains(item: string): bool => false;",
                 "Console.WriteLine(_t.Contains(3));", "True\n");
}

// §22.5: an omitted optional parameter does not make the overload a match.
BEZEL_TEST(constraint_bound_member_overload_order_10847,
           an_overload_with_an_optional_parameter_is_not_the_bounds_member_spec_11_2) {
    expectPrints("public method Add(item: int, times: int := 2) "
                 "Console.WriteLine(\"other\"); end Add;",
                 "_t.Add(7);", "match 7\n");
}

// The enumeration member, whose result the caller owns.
BEZEL_TEST(constraint_bound_member_overload_order_10847,
           the_bounds_get_enumerator_is_reached_past_an_overload_spec_11_2) {
    expectPrints(
        "public method GetEnumerator(tag: string): owned IEnumerator<int> "
        "=> new Array<int>(0).GetEnumerator();",
        "using var e := _t.GetEnumerator(); var n := 0; "
        "while e.MoveNext() do n := n + e.Current; end; "
        "Console.WriteLine(n);",
        "9\n");
}

// "the same number of type parameters of its own, the same parameter
// modifiers".
BEZEL_TEST(constraint_bound_member_overload_order_10847,
           a_generic_a_ref_and_an_out_overload_are_not_the_bounds_member_spec_11_2) {
    expectPrints("public method Add<X>(item: int) "
                 "Console.WriteLine(\"other\"); end Add;",
                 "_t.Add(7);", "match 7\n");
    expectPrints("public method Add(ref item: int) "
                 "Console.WriteLine(\"other\"); end Add;",
                 "_t.Add(7);", "match 7\n");
    expectPrints("public method Add(out item: int) item := 1; "
                 "Console.WriteLine(\"other\"); end Add;",
                 "_t.Add(7);", "match 7\n");
}

// "judged at the implementing type's declaration with its own type parameters
// abstract, never per instantiation": `Add(item: int)` is not the member of
// `ICollection<V>`, though the two coincide at `L<int>`.
BEZEL_TEST(constraint_bound_member_overload_order_10847,
           the_match_is_judged_at_the_declaration_spec_11_2) {
    const JitResult r = runAot(
        "module M10847; import System; import System.Collections; "
        "public class L<V>: ICollection<V> "
        "public method Add(item: int) Console.WriteLine(\"other\"); end Add; "
        "public pure property Count: int => 0; "
        "public property IsReadOnly: bool => false; "
        "public method Add(item: V) Console.WriteLine($\"match {item}\"); "
        "end Add; public method Clear() end Clear; "
        "public method Contains(item: V): bool => true; "
        "public method Remove(item: V): bool => false; "
        "public method GetEnumerator(): owned IEnumerator<V> "
        "=> new Array<V>(0).GetEnumerator(); end L; "
        "public class U public static method N<T>(xs: T) "
        "where T: ICollection<int> xs.Add(7); end N; end U; "
        "public class Program public static method Main(): int "
        "using var l := new L<int>(); U.N<L<int>>(l); "
        "return 0; end Main; end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "match 7\n");
}

// A static method implements no instance member, so the class does not
// conform. Before the fix the declaration was accepted.
BEZEL_TEST(constraint_bound_member_overload_order_10847,
           a_static_method_is_not_the_bounds_member_spec_11_2) {
    const JitResult r = runAot(
        "module M10847; import System; import System.Collections; "
        "public class L: ICollection<int> "
        "public pure property Count: int => 0; "
        "public property IsReadOnly: bool => false; "
        "public static method Add(item: int) Console.WriteLine(\"static\"); "
        "end Add; public method Clear() end Clear; "
        "public method Contains(item: int): bool => true; "
        "public method Remove(item: int): bool => false; "
        "public method GetEnumerator(): owned IEnumerator<int> "
        "=> new Array<int>(0).GetEnumerator(); end L; "
        "public class U public static method N<T>(xs: T) "
        "where T: ICollection<int> xs.Add(7); end N; end U; "
        "public class Program public static method Main(): int "
        "using var l := new L(); U.N<L>(l); "
        "return 0; end Main; end Program;");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    bool named = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find("does not implement inherited abstract member "
                           "`Add`") != std::string::npos)
            named = true;
    BEZEL_EXPECT_TRUE(named);
}
