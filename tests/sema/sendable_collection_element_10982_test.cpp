// fix #10982 (stdlib §4 / spec §41.1, v0.376): a borrowing collection's
// ELEMENT condition.
//
// stdlib §4, verbatim: "A borrowing collection (`Array<T>`, `LinkedList<T>`,
// `Set<T>`, `Stack<T>`, `Queue<T>`, `Dictionary<K, V>`, `SortedDictionary<K,
// V>`, `SortedSet<T>`) is sendable iff its element category (spec §41.1) is
// sendable-value, `string` or `Type` — copy and shared-immutable slots; for
// the maps, the key's and the value's categories both. At class elements a
// borrowing collection carries borrows and is not sendable."
//
// The compiler read a list of element kinds of its own — a primitive, a user
// record — and so refused every element kind §30.14's value-type rule admits:
// an enum ("All primitives and enums are sendable"), an inline array ("an
// inline array … iff its element type is sendable"), a choice (per §35.12), a
// `Type` ("`string` and `Type` are sendable") and the standard library's own
// value records. The MAPS — `Dictionary<K, V>`, `SortedDictionary<K, V>` —
// were not read at all, so every one of them was refused.
//
// The same condition is the key condition of the maps, of `OwningDictionary<K,
// V>` (stdlib §4.9: "Its keys are held as a borrowing map's are") and of
// `Counter<K>` (stdlib §4.20: "the borrowing maps' key condition"), and the
// `OwningDictionary` arm read a USER class only — a built-in class carries no
// declaration in a type position (#1463) — so `OwningDictionary<Mutex, Sess>`
// was admitted although the map carries borrows at its keys.
//
// Every row is red on the base: the base refuses the programs the first five
// rows run, and admits the program the last row refuses. The elements that
// must stay refused (a class element, a borrow-bearing record, a task, a
// cancellation source, a function type) are conformance-corpus cases.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageCount;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

void didNotCrash(const bezel::test::JitResult& r, int exitCode,
                 const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// A program whose only question is whether `ARG` satisfies `where T: sendable`.
std::string admitted(const std::string& arg, const std::string& decls) {
    return "module M;\nimport System;\n" + decls +
           "public class Chk<T> where T: sendable\n"
           "  public static method Ok(): int => 7;\n"
           "end Chk;\n"
           "public class Program\n"
           "  public static method Main(): int\n"
           "    Console.WriteLine(Chk<" + arg + ">.Ok());\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

const std::string kEnum = "public enum Col\n  Red, Green;\nend Col;\n";
const std::string kChoice =
    "public choice Opt<T>\n  Some(value: T),\n  None;\nend Opt;\n";

}  // namespace

BEZEL_TEST(sendable_collection_element_10982,
           array_of_an_enum_element_admitted_spec_30_14) {
    auto r = runAot(admitted("Array<Col>", kEnum));
    didNotCrash(r, 0, "7\n");
}

BEZEL_TEST(sendable_collection_element_10982,
           array_of_an_inline_array_element_admitted_spec_30_14) {
    auto r = runAot(admitted("Array<[2]int>", ""));
    didNotCrash(r, 0, "7\n");
}

BEZEL_TEST(sendable_collection_element_10982,
           array_of_a_choice_element_admitted_spec_30_14) {
    auto r = runAot(admitted("Array<Opt<int>>", kChoice));
    didNotCrash(r, 0, "7\n");
}

BEZEL_TEST(sendable_collection_element_10982,
           array_of_a_type_element_admitted_spec_30_14) {
    auto r = runAot(admitted("Array<Type>", ""));
    didNotCrash(r, 0, "7\n");
}

BEZEL_TEST(sendable_collection_element_10982,
           dictionary_of_primitive_slots_admitted_spec_30_14) {
    auto r = runAot(admitted("Dictionary<int, int>", ""));
    didNotCrash(r, 0, "7\n");
}

BEZEL_TEST(sendable_collection_element_10982,
           owning_dictionary_at_a_built_in_class_key_refused_stdlib_4_9) {
    auto r = runAot(
        "module M;\n"
        "import System;\n"
        "import System.Threading;\n"
        "import System.Collections;\n"
        "public sealed class Sess\n"
        "  public property N: int := 1;\n"
        "end Sess;\n"
        "public class Chk<T> where T: sendable\n"
        "  public static method Ok(): int => 7;\n"
        "end Chk;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Chk<OwningDictionary<Mutex, Sess>>.Ok());\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_EQ(
        diagnosticMessageCount(r, "does not satisfy the constraint `where T: sendable`"),
        1);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
