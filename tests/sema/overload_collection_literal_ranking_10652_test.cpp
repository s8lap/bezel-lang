// fix #10652 (§22.6 *Collection-literal arguments*, v0.368): a collection
// literal has no static type, so its elements decide applicability and ranking
// at an argument position. "The candidate is exact at the position when every
// element is exact at that type, and converting otherwise".
//
// Before the fix the literal was graded exact at every candidate that admitted
// it, so a call that only the elements decide was reported as ambiguous, or
// took the first declared candidate.
//
// Every row runs both declaration orders: overload resolution reads none.

#include <string>
#include <utility>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace {

constexpr const char* kPrelude =
    "module M10652; import System; import System.Collections; "
    "public class Item public N: int := 1; end Item; "
    "public class Bag<T>: ICollectionLiteralTarget<Bag<T>, T> "
    "public static method FromCollectionLiteral(items: ReadOnlyArraySpan<T>): "
    "owned Bag<T> return new Bag<T>(); end FromCollectionLiteral; end Bag; "
    "public class ItemBag: ICollectionLiteralTarget<ItemBag, Item> "
    "public static method FromCollectionLiteral(items: Array<int>): "
    "owned ItemBag return new ItemBag(); end FromCollectionLiteral; "
    "public static method FromCollectionLiteral(items: "
    "ReadOnlyArraySpan<Item>): owned ItemBag return new ItemBag(); "
    "end FromCollectionLiteral; end ItemBag; ";

std::string mainWith(const std::string& body) {
    return "public class Program public static method Main(): int " + body +
           " return 0; end Main; end Program;";
}

// `F` overloaded at the parameter lists `first` and `second`; each overload
// prints its own list.
std::string methodProgram(const std::string& first, const std::string& second,
                          const std::string& body) {
    const auto overload = [](const std::string& params) {
        return "public method F(" + params + ") Console.WriteLine(\"" + params +
               "\"); end F; ";
    };
    return std::string(kPrelude) + "public class C " + overload(first) +
           overload(second) + "end C; " +
           mainWith("var c := new C(); " + body);
}

std::string constructorProgram(const std::string& first,
                               const std::string& second,
                               const std::string& body) {
    const auto overload = [](const std::string& params) {
        return "public constructor(" + params + ") Console.WriteLine(\"" +
               params + "\"); end constructor; ";
    };
    return std::string(kPrelude) + "public class K " + overload(first) +
           overload(second) + "end K; " + mainWith(body);
}

using Program = std::string (*)(const std::string&, const std::string&,
                                const std::string&);

void expectSelects(Program program, const std::string& selected,
                   const std::string& other, const std::string& body) {
    for (const auto& [first, second] :
         {std::pair{selected, other}, std::pair{other, selected}}) {
        const JitResult r = runAot(program(first, second, body));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, selected + "\n");
    }
}

bool reports(const JitResult& r, const std::string& text) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(text) != std::string::npos) return true;
    return false;
}

// "bind it to a local of the intended type and pass the local" (§22.6).
constexpr const char* kLiteralRemedy =
    "bind the collection literal to a local of the intended type and pass the "
    "local";

void expectAmbiguousAt(Program program, const std::string& callee,
                       const std::string& a, const std::string& b,
                       const std::string& body,
                       const std::string& remedy = kLiteralRemedy) {
    for (const auto& [first, second] : {std::pair{a, b}, std::pair{b, a}}) {
        const JitResult r = runAot(program(first, second, body));
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(reports(r, "ambiguous call to `" + callee + "`"));
        BEZEL_EXPECT_TRUE(reports(r, remedy));
    }
}

void expectAmbiguous(const std::string& a, const std::string& b,
                     const std::string& body,
                     const std::string& remedy = kLiteralRemedy) {
    expectAmbiguousAt(methodProgram, "F", a, b, body, remedy);
}

// Elements of the types a grader with a list of known types had no row for: a
// task, a function value, a range. §22.6 grades "each element ... as this
// section grades an argument", whatever its type: exact at its own type,
// converting at `Object` and at a base (§5.1).
constexpr const char* kTaskElement =
    "using var t: Task<int> := Task.FromResult(1); ";
constexpr const char* kFunctionElement =
    "var f: (int) -> int := lambda(x: int): int => x + 1; ";
constexpr const char* kRangeElement = "var r: Range<int> := 0..3; ";

}  // namespace

// The section's own example: "`F([5, 6])` against `F(xs: Array<double>)`
// beside `F(xs: Array<int>)` selects the second, where both constants are
// exact".
BEZEL_TEST(overload_collection_literal_ranking_10652,
           exact_elements_select_the_method_spec_22_6) {
    expectSelects(methodProgram, "xs: Array<int>", "xs: Array<double>",
                  "c.F([5, 6]);");
}

BEZEL_TEST(overload_collection_literal_ranking_10652,
           exact_elements_select_the_constructor_spec_22_6) {
    expectSelects(constructorProgram, "xs: Array<int>", "xs: Array<double>",
                  "using var k := new K([5, 6]);");
}

// §22.10: a primary constructor is a candidate beside the body constructors.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           exact_elements_select_the_primary_constructor_spec_22_6) {
    const JitResult r = runAot(
        std::string(kPrelude) +
        "public class K(xs: Array<int>) "
        "public constructor(ys: Array<double>) this(new Array<int>(0)); "
        "Console.WriteLine(\"body\"); end constructor; "
        "public property N: int => 1; end K; " +
        mainWith("using var k := new K([5, 6]); Console.WriteLine(\"done\");"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "done\n");
}

BEZEL_TEST(overload_collection_literal_ranking_10652,
           exact_elements_select_the_imported_constructor_spec_22_6) {
    const std::string onDouble =
        "public constructor(xs: Array<double>) Console.WriteLine(\"double\"); "
        "end constructor; ";
    const std::string onInt =
        "public constructor(xs: Array<int>) Console.WriteLine(\"int\"); "
        "end constructor; ";
    for (const std::string& set : {onDouble + onInt, onInt + onDouble}) {
        const JitResult r = runAotModules(
            {ModuleSource{"Lib", "module Lib; import System; public class K " +
                                     set + "end K;"},
             ModuleSource{"App", "module App; import System; import Lib; " +
                                     mainWith("using var k := new Lib.K([5, 6]);")}},
            "App");
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_EQ(r.stdoutText, "int\n");
    }
}

// "a nested literal by this paragraph".
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_nested_literal_is_graded_by_its_elements_spec_22_6) {
    expectSelects(methodProgram, "xs: Array<Array<int>>",
                  "xs: Array<Array<double>>", "c.F([[1, 2], [3]]);");
}

// "a key and a value each at its own".
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_dictionary_literal_is_graded_by_keys_and_values_spec_22_6) {
    expectSelects(methodProgram, "d: Dictionary<string, int>",
                  "d: Dictionary<string, double>", "c.F([\"a\": 1]);");
    expectSelects(methodProgram, "d: Dictionary<int, int>",
                  "d: Dictionary<long, int>", "c.F([1: 1]);");
}

// "At a nullable parameter `C?` the literal is applicable where it is at `C`,
// and converting."
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_nullable_parameter_converts_spec_22_6) {
    expectSelects(methodProgram, "xs: Array<int>", "xs: Array<int>?",
                  "c.F([5, 6]);");
}

// §15.4.1: a user type is a target at the element type its factory declares.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_user_literal_target_is_graded_at_its_element_type_spec_22_6) {
    expectSelects(methodProgram, "b: Bag<int>", "b: Bag<double>",
                  "c.F([5, 6]);");
}

// §15.4.1: "The element type is the conformance's `T` — read from the
// declaration", so an overload of the factory declared before it does not say.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_user_literal_target_takes_the_conformances_element_type_spec_15_4_1) {
    expectSelects(methodProgram, "xs: Array<int>", "b: ItemBag", "c.F([5]);");
}

// "each element graded as this section grades an argument": an element of a
// built-in type reaches its nullable view, that of an interface it implements,
// and its base class (§5.1).
BEZEL_TEST(overload_collection_literal_ranking_10652,
           an_element_of_a_built_in_type_converts_as_an_argument_does_spec_22_6) {
    expectSelects(methodProgram, "xs: Array<Array<int>?>", "xs: Array<string>",
                  "var a: Array<int> := [7]; c.F([a]);");
    expectSelects(methodProgram, "xs: Array<IEnumerable<int>?>",
                  "xs: Array<string>", "var a: Array<int> := [7]; c.F([a]);");
    expectSelects(methodProgram, "xs: Array<Task>, n: int",
                  "xs: Array<Object>, n: long",
                  "using var t: Task<int> := Task.FromResult(1); c.F([t], 1);");
}

// Control, green on the base and red under a grader of elements that does not
// see that conversion: the candidate the element converts to is applicable, so
// the second argument decides, and a constructor is found.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_converting_element_keeps_its_candidate_applicable_spec_22_6) {
    expectSelects(methodProgram, "xs: Array<IEnumerable<int>>, n: int",
                  "xs: Array<Object>, n: long",
                  "var a: Array<int> := [7]; c.F([a], 1);");
    expectSelects(methodProgram, "d: Dictionary<string, IEnumerable<int>>, n: int",
                  "d: Dictionary<string, Object>, n: long",
                  "var a: Array<int> := [7]; c.F([\"k\": a], 1);");
    expectSelects(methodProgram, "xs: Array<IEnumerable<int>>",
                  "xs: Array<Array<double>>",
                  "var a: Array<int> := [7]; c.F([a]);");
    expectSelects(constructorProgram, "xs: Array<IEnumerable<int>>",
                  "xs: Array<Array<double>>",
                  "var a: Array<int> := [7]; using var k := new K([a]);");
}

// "`string?` beside `Object?`, on a `null` argument is ambiguous": an argument
// and an element have one grader.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_null_argument_separates_no_candidate_spec_22_6) {
    expectAmbiguous("s: string?", "s: Object?", "c.F(null);", "F(Object?)");
}

// "a read of a binding §7.4 has narrowed non-null is of its non-nullable
// type": an element is graded as an argument is.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_narrowed_element_is_exact_at_its_non_nullable_type_spec_22_6) {
    expectSelects(methodProgram, "xs: Array<string>", "xs: Array<string?>",
                  "var s: string? := \"q\"; if s = null then return 1; end; "
                  "c.F([s]);");
}

// The literal decides beside an argument of a built-in generic type too.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           the_literal_ranks_beside_a_built_in_generic_argument_spec_22_6) {
    expectSelects(methodProgram, "xs: Array<int>, ys: Array<string>",
                  "xs: Array<double>, ys: Array<string>",
                  "var ys: Array<string> := [\"a\"]; c.F([5, 6], ys);");
}

// And at a constructor, where the argument beside the literal is exact at
// every candidate.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           the_literal_ranks_beside_a_built_in_generic_argument_of_a_constructor_spec_22_6) {
    expectSelects(constructorProgram, "xs: Array<int>, ys: Array<string>",
                  "xs: Array<double>, ys: Array<string>",
                  "var ys: Array<string> := [\"a\"]; "
                  "using var k := new K([5, 6], ys);");
}

// And beside an argument of a constructed type that the candidates take at
// different types.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           the_literal_ranks_beside_a_converting_argument_of_a_constructor_spec_22_6) {
    expectSelects(constructorProgram, "xs: Array<int>, ys: Array<string>",
                  "xs: Array<double>, ys: IEnumerable<string>",
                  "var ys: Array<string> := [\"a\"]; "
                  "using var k := new K([5, 6], ys);");
}

// "The collection type itself is not ranked, and an empty literal is exact at
// every target it can have".
BEZEL_TEST(overload_collection_literal_ranking_10652,
           an_ambiguity_names_the_local_as_the_remedy_spec_22_6) {
    expectAmbiguous("xs: Array<int>", "xs: Set<int>", "c.F([5, 6]);");
    expectAmbiguous("xs: Array<int>", "xs: Array<string>", "c.F([]);");
    expectAmbiguous("xs: Array<Item>", "xs: OwningArray<Item>",
                    "c.F([new Item()]);");
}

// §5.1's constant narrowing converts at both, so neither is better; and an
// exact literal does not outweigh a converting second argument.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           converting_elements_do_not_separate_candidates_spec_22_6) {
    expectAmbiguous("xs: Array<byte>", "xs: Array<short>", "c.F([5, 6]);");
    expectAmbiguous("xs: Array<double>, n: int", "xs: Array<int>, n: long",
                    "c.F([5, 6], 1);");
    // A `null` element "is graded alike at every candidate it reaches".
    expectAmbiguous("xs: Array<string?>", "xs: Array<Item?>", "c.F([null]);");
}

// An element of any type is graded, not only one of a type the grader lists:
// `[t]`, `t: Task<int>`, is exact at `Array<Task<int>>` and converts at
// `Array<Object>`. The declaration order decides nothing.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           an_element_of_any_type_is_graded_at_a_method_spec_22_6) {
    expectSelects(methodProgram, "xs: Array<Task<int>>", "xs: Array<Object>",
                  std::string(kTaskElement) + "c.F([t]);");
    expectSelects(methodProgram, "xs: Array<((int) -> int)>",
                  "xs: Array<Object>",
                  std::string(kFunctionElement) + "c.F([f]);");
    expectSelects(methodProgram, "xs: Array<Range<int>>", "xs: Array<Object>",
                  std::string(kRangeElement) + "c.F([r]);");
    // `Task<int>` converts at `Task` and at `Object` alike (§5.1): "it never
    // silently selects one".
    expectAmbiguous("xs: Array<Task>", "xs: Array<Object>",
                    std::string(kTaskElement) + "c.F([t]);");
}

BEZEL_TEST(overload_collection_literal_ranking_10652,
           an_element_of_any_type_is_graded_at_a_constructor_spec_22_6) {
    expectSelects(constructorProgram, "xs: Array<Task<int>>",
                  "xs: Array<Object>",
                  std::string(kTaskElement) + "using var k := new K([t]);");
    expectSelects(constructorProgram, "xs: Array<((int) -> int)>",
                  "xs: Array<Object>",
                  std::string(kFunctionElement) + "using var k := new K([f]);");
    expectSelects(constructorProgram, "xs: Array<Range<int>>",
                  "xs: Array<Object>",
                  std::string(kRangeElement) + "using var k := new K([r]);");
    expectAmbiguousAt(constructorProgram, "new K", "xs: Array<Task>",
                      "xs: Array<Object>",
                      std::string(kTaskElement) + "using var k := new K([t]);");
}

// Round 4 of this fix. A named type converts to another along its
// declarations (§5.1 *Reference conversions*), the generated `IDisposable` of
// a class among them (§28.2: "Every class implicitly implements
// `IDisposable`"), and the grade of such a pair is the declared-supertype
// relation's (sema/DeclaredSupertypes.hpp).

// The control of that relation: green on the base, where the call ran the
// second overload in both orders, and red when a pair is called "not
// applicable" from a list of supertypes that was not read in full — an
// earlier attempt at this fix knew no `IDisposable` of `Task<int>` and ran
// the `Object` overload.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_plain_call_keeps_the_candidate_its_argument_converts_to_by_declaration_spec_5_1_28_2) {
    expectSelects(methodProgram, "x: IDisposable, n: int", "x: Object, n: long",
                  std::string(kTaskElement) + "c.F(t, 1);");
}

// §22.6: a candidate is better when it is "better-or-equal on every argument
// position and strictly better (an exact match where the other converts) on
// at least one". A class value, and a literal of one, convert at `Object` and
// at `IDisposable` alike; the constant `1` is exact at `int` only. The base
// took the `Object` candidate in both orders.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           the_exact_argument_decides_between_two_reference_conversions_spec_22_6) {
    expectSelects(methodProgram, "x: IDisposable, n: int", "x: Object, n: long",
                  "using var it := new Item(); c.F(it, 1);");
    expectSelects(methodProgram, "xs: Array<IDisposable>, n: int",
                  "xs: Array<Object>, n: long",
                  std::string(kTaskElement) + "c.F([t], 1);");
}

// §5.1: reference conversions "rank co-equal with the other implicit
// conversions", so one argument that converts at both candidates separates
// neither. The base ran the first declared.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           two_reference_conversions_of_one_argument_are_ambiguous_spec_22_6) {
    expectAmbiguousAt(methodProgram, "F", "x: Object", "x: IDisposable",
                      std::string(kTaskElement) + "c.F(t);",
                      "no overload is unambiguously better (§22.6)");
}

// §5.1: "class to base class, transitively". `Item` derives from no built-in
// class, so the `Task<int>` candidate is not applicable and the other is the
// call's. The base ran the `Task<int>` overload on an `Item` in both orders.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_class_is_not_applicable_at_a_built_in_class_it_does_not_derive_from_spec_5_1) {
    expectSelects(methodProgram, "x: IDisposable", "x: Task<int>",
                  "using var it := new Item(); c.F(it);");
}

// An element that converts by a declaration: a task and a user class at
// `IDisposable` (§28.2). The base refused the call in one declaration order.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           an_element_converts_at_the_generated_IDisposable_spec_28_2) {
    expectSelects(methodProgram, "xs: Array<IDisposable>", "xs: Array<string>",
                  std::string(kTaskElement) + "c.F([t]);");
    expectSelects(methodProgram, "xs: Array<IDisposable>", "xs: Array<string>",
                  "using var it := new Item(); c.F([it]);");
}

// §22.6: "A candidate is applicable at the position when its parameter type,
// after substitution, is a target the literal can have", and §15.4 gives a
// literal no interface target. Either constructor alone is refused; the base
// compiled the pair and ran no constructor body.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_literal_is_applicable_at_no_interface_typed_constructor_parameter_spec_15_4) {
    const std::string a = "xs: IEnumerable<int>", b = "xs: IEnumerable<string>";
    for (const auto& [first, second] : {std::pair{a, b}, std::pair{b, a}}) {
        const JitResult r = runAot(constructorProgram(
            first, second, "using var k := new K([5, 6]);"));
        BEZEL_EXPECT_FALSE(r.ran);
        BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
        BEZEL_EXPECT_TRUE(
            reports(r, "no overload of `new K` is applicable to these arguments"));
    }
}

constexpr const char* kSequence =
    "using var xs: Array<int> := [3, 1, 2]; ";
constexpr const char* kLazy = "xs.Where(lambda(q) => q > 1)";

// §22.6: "one candidate is better than another when the better candidate
// requires no implicit conversion (the argument's static type matches the
// parameter type exactly)". The result of a deferred operator is an
// `IEnumerable<T>` (stdlib §5), whose type has no name in the compiler: it is
// exact there and reaches no array and no set (§5.1). An earlier form of this
// fix called it exact at every built-in generic of the same argument and ran
// the array constructor on the iterator. The base ran the first declared.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_lazy_sequence_is_graded_as_the_interface_it_is_spec_22_6) {
    expectSelects(constructorProgram, "a: Array<double>, b: IEnumerable<int>",
                  "a: Array<int>, b: Set<int>",
                  std::string(kSequence) + "using var k := new K([5], " + kLazy +
                      ");");
    // No literal: the column stays undecided (#6690), and the constructor that
    // takes the sequence is declared first.
    const std::string sequence = "x: IEnumerable<int>, n: long";
    const JitResult r = runAot(constructorProgram(
        sequence, "x: Array<int>, n: int",
        std::string(kSequence) + "using var k := new K(" + kLazy + ", 1);"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, sequence + "\n");
}

// A library value read from a library member is of the type its annotation
// names (stdlib §2.5): exact at `DateTime`, converting at `Object`, as an
// argument and as an element. "When a non-generic candidate and a generic
// candidate are both applicable ... the non-generic candidate is selected."
// The base refused the literal as ambiguous.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_library_value_is_exact_at_its_own_type_spec_22_6) {
    const std::string now = "var n := DateTime.UtcNow; ";
    expectSelects(methodProgram, "xs: Array<DateTime>", "xs: Array<Object>",
                  now + "c.F([n]);");
    expectSelects(methodProgram, "x: DateTime", "x: Object", now + "c.F(n);");
    const std::string exact =
        "public method F(x: DateTime, y: int) Console.WriteLine(\"DateTime\"); "
        "end F; ";
    const std::string generic =
        "public method F<T>(x: T, y: int) Console.WriteLine(\"T\"); end F; ";
    for (const std::string& pair : {exact + generic, generic + exact}) {
        const JitResult r = runAot(
            std::string(kPrelude) + "public class C " + pair + "end C; " +
            mainWith("var c := new C(); " + now + "c.F(n, 1);"));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.stdoutText, std::string("DateTime\n"));
    }
}

// §22.6: "each of two candidates is exact on a different argument", so
// neither is better. The base ran the first declared constructor.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_library_value_and_a_constant_that_disagree_are_ambiguous_spec_22_6) {
    const std::string now = "var n := DateTime.UtcNow; ";
    expectAmbiguousAt(constructorProgram, "new K", "a: Array<double>, b: DateTime",
                      "a: Array<int>, b: Object",
                      now + "using var k := new K([5], n);",
                      "no overload is unambiguously better (§22.6)");
    expectAmbiguousAt(methodProgram, "F", "x: DateTime, n: long",
                      "x: Object, n: int", now + "c.F(n, 1);",
                      "no overload is unambiguously better (§22.6)");
}

// The same value type inside a constructed type. The base ran the first
// declared constructor.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_library_value_type_is_known_inside_an_array_spec_22_6) {
    expectSelects(constructorProgram, "a: Array<int>, b: Array<DateTime>",
                  "a: Array<double>, b: IEnumerable<DateTime>",
                  std::string(kSequence) +
                      "using var ds := xs.Select(lambda(q) => DateTime.UtcNow)"
                      ".ToArray(); using var k := new K([5], ds);");
}

// §5.1: a record converts "by declaration", and stdlib §2.5 declares
// `DateTime` an `IComparable<DateTime>`, §6.1 `TimeoutException` an
// `IFailure`. The base ran the first declared.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_library_element_reaches_the_interfaces_its_library_names_spec_5_1) {
    expectSelects(methodProgram, "xs: Array<IComparable<DateTime>>",
                  "xs: Array<string>", "var n := DateTime.UtcNow; c.F([n]);");
    expectSelects(constructorProgram, "xs: Array<IFailure>", "xs: Array<string>",
                  "using var e := new TimeoutException(\"t\"); "
                  "using var k := new K([e]);");
}

// A library class read from a library member (stdlib §3.2, §4.19) is of its
// own type too. The base ran no candidate for the encoding and called the
// literal ambiguous.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_library_class_is_exact_at_its_own_type_spec_22_6) {
    expectSelects(methodProgram, "x: Encoding", "x: Object",
                  "c.F(Encoding.UTF8);");
    const std::string frozen =
        std::string(kSequence) + "using var f := FrozenArray.From(xs); ";
    expectSelects(methodProgram, "x: FrozenArray<int>", "x: IEnumerable<int>",
                  frozen + "c.F(f);");
    expectSelects(methodProgram, "xs: Array<FrozenArray<int>>",
                  "xs: Array<Object>", frozen + "c.F([f]);");
}

// A lazy sequence inside another type is the `IEnumerable<int>` it is. The
// base ran the first declared constructor. At the method each candidate is
// exact on a different argument (§22.6), so neither is better.
BEZEL_TEST(overload_collection_literal_ranking_10652,
           a_task_of_a_lazy_sequence_is_graded_by_its_name_spec_22_6) {
    const std::string task =
        std::string(kSequence) +
        "using var n := Task.FromResult(xs.Where(lambda(q) => q > 0)); ";
    expectSelects(constructorProgram,
                  "a: Array<int>, b: Task<IEnumerable<int>>",
                  "a: Array<double>, b: Task<Array<int>>",
                  task + "using var k := new K([5], n);");
    expectAmbiguousAt(methodProgram, "F", "x: Object, n: int",
                      "x: Task<IEnumerable<int>>, n: long", task + "c.F(n, 1);",
                      "no overload is unambiguously better (§22.6)");
}
