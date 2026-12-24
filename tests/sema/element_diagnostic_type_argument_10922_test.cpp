// fix #10922 (stdlib §4.19 / §6.4, v0.377): the `FrozenArray<T>` and
// `Atomic<T>` element diagnostics spelled the type PARAMETER's name, never
// the offending type ARGUMENT.
//
// THE DEFECT. stdlib §4.19 quotes the message with the type parameter's
// name: "FrozenArray<T> requires a sendable value type or string; T is not
// eligible." The compiler printed that text VERBATIM, so a program whose
// element type is a class was told "T is not eligible" — naming nothing the
// reader wrote. stdlib §4.19 (v0.377) settles the reading: "In the message,
// `T` stands for the type argument at the instantiation: `FrozenArray<Dog>`
// is reported as 'FrozenArray<Dog> requires … ; Dog is not eligible'"; and
// stdlib §6.4 (v0.377) says the same of the `Atomic<T>` message ("As in
// §4.19, `T` in the message stands for the type argument").
//
// §3.6 rule 2 asks for the same: "a diagnostic naming the property, the
// offending type argument, and the structural reason".
//
// The CHAIN spelling is the one the fix has to get right: in a chain of
// generic methods, the argument that ARRIVES at the `FrozenArray` is the one
// to name — "not the type parameter of a method on the way" (the ruling of
// #10922).
//
// ORACLE: `runAot` (the AOT pipeline). Every row here asserts the diagnostic
// BY TEXT (not the mere presence of an error) — a rejection for an unrelated
// reason cannot pass, and the TEXT is the rule under test.
// `failedAtCompileTimeWithRealLocation` asserts the diagnostic carries a real
// source location (not the 0:0 placeholder a synthetic diagnostic carries).
//
// The MUST-STILL-ADMIT shapes — a `FrozenArray<int>`, a `FrozenArray<string>`,
// a `FrozenArray<Record>`, an `Atomic<int>`, an `Atomic<bool>` — are green on
// the base too, so they are NOT gtest rows (a green-on-base row pins
// nothing); they live in the lane's corpus-candidates directory with the
// deciding spec sentence.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// Is there an error diagnostic that carries `needle`?
bool hasDiagWith(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// THE DIRECT USE: `FrozenArray<Dog>` names a class element type, so §4.19
// refuses it — and the message names `Dog`.
//
// WITHOUT the fix: the message reads "FrozenArray<T> requires a sendable
// value type or string; T is not eligible", naming the type PARAMETER.
const char* kDirectFrozenArray =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var dogs := new Array<Dog>();\n"
    "    using var frozen := FrozenArray<Dog>.From(dogs);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// THE CHAIN: a generic METHOD's own parameter names the element type, and the
// method is called with `Dog` — so the argument that ARRIVES at the
// `FrozenArray` is `Dog`, and the message names THAT, not the method's type
// parameter `T`.
//
// WITHOUT the fix: the message reads "… ; T is not eligible", naming the
// type parameter of the method on the way.
const char* kChainedFrozenArray =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class Freezer\n"
    "  public static method Length<T>(a: Array<T>): int\n"
    "    using var z := FrozenArray<T>.From(a);\n"
    "    return z.Length;\n"
    "  end Length;\n"
    "end Freezer;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var dogs := new Array<Dog>();\n"
    "    Console.WriteLine(Freezer.Length(dogs));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// THE ATOMIC twin: `Atomic<double>` names a floating-point type, so §6.4
// refuses it — and the message names `double`.
//
// WITHOUT the fix: the message reads "Atomic<T> requires a cell-sized
// primitive type; T is not eligible".
const char* kAtomicDouble =
    "module M;\n"
    "import System;\n"
    "import System.Threading;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    var a := new Atomic<double>(1.5);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The direct use: the §4.19 message names the offending type ARGUMENT.
//
// WITHOUT the fix: the row fails on "the message names `Dog`".
BEZEL_TEST(element_diagnostic_type_argument_10922,
           frozen_array_message_names_the_type_argument_spec_4_19) {
    JitResult r = runAot(kDirectFrozenArray);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasDiagWith(
        r, "FrozenArray<Dog> requires a sendable value type or string; "
           "Dog is not eligible"));
    // The type PARAMETER's name must not stand in for the argument.
    BEZEL_EXPECT_FALSE(hasDiagWith(r, "T is not eligible"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The chain: the argument that ARRIVES at the `FrozenArray` is named — the
// type parameter of the method on the way is not.
//
// WITHOUT the fix: the row fails on "the message names `Dog`".
BEZEL_TEST(element_diagnostic_type_argument_10922,
           frozen_array_chain_message_names_the_arriving_argument_spec_4_19) {
    JitResult r = runAot(kChainedFrozenArray);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasDiagWith(
        r, "FrozenArray<Dog> requires a sendable value type or string; "
           "Dog is not eligible"));
    BEZEL_EXPECT_FALSE(hasDiagWith(r, "T is not eligible"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The `Atomic<T>` twin: the §6.4 message names the offending type ARGUMENT.
//
// WITHOUT the fix: the row fails on "the message names `double`".
BEZEL_TEST(element_diagnostic_type_argument_10922,
           atomic_message_names_the_type_argument_spec_6_4) {
    JitResult r = runAot(kAtomicDouble);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasDiagWith(
        r, "Atomic<double> requires a cell-sized primitive type; double is "
           "not eligible"));
    BEZEL_EXPECT_FALSE(hasDiagWith(r, "T is not eligible"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
