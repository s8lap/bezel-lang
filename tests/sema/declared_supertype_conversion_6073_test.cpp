// narrow #6073 (§5.1 *Reference conversions*, §14.2 *Interface conformance*,
// v0.370): a named type converts to another named type only along its
// declarations — "class to base class, transitively", "a type to an interface
// it implements or conforms to", "interface to extended interface" — and a
// type conforms to an interface "exactly when" a declaration lists it,
// `IDisposable` being "the only interface a class conforms to unlisted".
//
// Before the fix the assignment check accepted a pair of named types that none
// of its rows named: a `Dog` was stored in an `IAsyncDisposable` variable, an
// `Array<int>` in a `Stream` one. The check now asks the declared-supertype relation
// (sema/DeclaredSupertypes.hpp), which reads a user type's inheritance clause
// and, for a built-in class or interface, the clause the standard library
// document declares (common/BuiltinDeclaredBases.hpp).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

constexpr const char* kPrelude =
    "module M6073; import System; import System.Collections; "
    "import System.Threading; import System.IO; import System.Buffers; "
    "public interface IShape method Area(): int; end IShape; "
    "public class Animal public A: int := 0; end Animal; "
    "public class Dog: Animal, IShape public method Area(): int => 1; end Dog; "
    "public class Disp: IDisposable destructor Console.WriteLine(\"d\"); "
    "end destructor; end Disp; "
    "public record Pt(X: int, Y: int); ";

// A value of type `source` stored in a local of type `target`.
std::string storing(const std::string& source, const std::string& target) {
    return std::string(kPrelude) + "public class C public static method M(v: " +
           source + ") var x: " + target + " := v; end M; end C; "
           "public class Program public static method Main(): int "
           "Console.WriteLine(\"ran\"); return 0; end Main; end Program;";
}

bool reports(const JitResult& r, const std::string& text) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(text) != std::string::npos) return true;
    return false;
}

void expectNoConversion(const std::string& source, const std::string& target,
                        const std::string& sourceHead,
                        const std::string& targetHead) {
    const JitResult r = runAot(storing(source, target));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reports(
        r, "the initializer for `x` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
    BEZEL_EXPECT_TRUE(reports(r, "`" + sourceHead + "` neither is `" +
                                     targetHead + "` nor derives from"));
}

void expectConverts(const std::string& source, const std::string& target) {
    const JitResult r = runAot(storing(source, target));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "ran\n");
}

}  // namespace

// §14.2 rule 1: "`IDisposable` is the only interface a class conforms to
// unlisted: to an interface that extends it (`IAsyncDisposable`,
// `IEnumerator<T>`), a class ... conforms only by listing it".
BEZEL_TEST(declared_supertype_conversion_6073,
           a_class_converts_to_no_interface_its_declarations_do_not_list_spec_14_2) {
    expectNoConversion("Dog", "IAsyncDisposable", "Dog", "IAsyncDisposable");
    expectNoConversion("Disp", "IAsyncDisposable", "Disp", "IAsyncDisposable");
    expectNoConversion("Dog", "IOwningList<Dog>", "Dog", "IOwningList");
}

// The standard library's own classes convert along the clauses the library
// declares (stdlib §4.4: `Array<T>: IList<T>, ...`), and to nothing else.
BEZEL_TEST(declared_supertype_conversion_6073,
           a_built_in_class_converts_to_no_class_the_library_does_not_declare_for_it_spec_5_1) {
    expectNoConversion("Array<int>", "Task", "Array", "Task");
    expectNoConversion("Array<int>", "Stream", "Array", "Stream");
    expectNoConversion("Set<int>", "StringBuilder", "Set", "StringBuilder");
    expectNoConversion("Dictionary<string, int>", "Array<int>", "Dictionary",
                       "Array");
}

// §5.1: "interface to extended interface, directly or transitively".
// `IEnumerable<T>` extends nothing (stdlib §4.12), `IShape` extends nothing.
BEZEL_TEST(declared_supertype_conversion_6073,
           an_interface_converts_to_no_interface_it_does_not_extend_spec_5_1) {
    expectNoConversion("IEnumerable<Dog>", "IFormattable", "IEnumerable",
                       "IFormattable");
    expectNoConversion("IEnumerable<Dog>", "IAsyncDisposable", "IEnumerable",
                       "IAsyncDisposable");
    expectNoConversion("IShape", "IAsyncEnumerable<Dog>", "IShape",
                       "IAsyncEnumerable");
}

// §5.1 converts a record "by declaration" to the interfaces it lists.
BEZEL_TEST(declared_supertype_conversion_6073,
           a_record_converts_to_no_interface_it_does_not_list_spec_5_1) {
    expectNoConversion("Pt", "IAsyncDisposable", "Pt", "IAsyncDisposable");
    // §14.2 rule 2: a library type conforms to what its library declaration
    // lists, never to a user's interface.
    expectNoConversion("DateTime", "IShape", "DateTime", "IShape");
}

// §12.9: "Variance applies only when the type argument is a reference type."
// `DictionaryEntry<K, V>` is a record (stdlib §4.8), so a dictionary, which is
// an `IEnumerable` of its entries, is no `IEnumerable<Object>`. The stored
// value crashed when it was enumerated.
BEZEL_TEST(declared_supertype_conversion_6073,
           a_dictionary_converts_to_no_enumerable_of_objects_spec_12_9) {
    const JitResult r =
        runAot(storing("Dictionary<string, int>", "IEnumerable<Object>"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(reports(
        r, "the initializer for `x` has a type that is not implicitly "
           "convertible to the target type (§5.1)"));
    expectConverts("Dictionary<string, int>",
                   "IEnumerable<DictionaryEntry<string, int>>");
}

// The control: the declared and the generated supertypes still convert. It is
// green on the base, and red when the relation misses the generated
// `IDisposable` of a built-in class (§28.2), a base class the library states
// (`Task<T>` to `Task`, stdlib §6.7), an extended interface
// (`IOrderedEnumerable<T>` to `IEnumerable<T>`, stdlib §5), or takes a library
// interface with a compiler-made symbol (`IComparable<T>`) for a user's.
BEZEL_TEST(declared_supertype_conversion_6073,
           the_declared_and_the_generated_supertypes_still_convert_spec_5_1_28_2) {
    expectConverts("Task<int>", "IDisposable");
    expectConverts("Task<int>", "Task");
    expectConverts("CancellationTokenSource", "IDisposable");
    expectConverts("FileStream", "Stream");
    expectConverts("IOrderedEnumerable<int>", "IEnumerable<int>");
    expectConverts("Dog", "IDisposable");
    expectConverts("Array<Dog>", "IEnumerable<Animal>");
    // interfaces the compiler gives a symbol of its own: no user's type
    expectConverts("DateTime", "IComparable<DateTime>");
    expectConverts("Guid", "IEquatable<Guid>");
    expectConverts("ReadOnlySpan<int>", "IReadOnlySpan<int>");
}
