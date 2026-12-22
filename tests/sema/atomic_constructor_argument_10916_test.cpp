// #10916 / stdlib §6.4, v0.366: `Atomic<T>` and `AtomicInteger<T>` declare
// `public constructor(initial: T);`. The argument converts to T by spec §5.1,
// as the argument of `Exchange(value: T)` does; anything else is a compile
// error. Each program below compiled, and the cell held a truncated value, 0,
// or 1.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

std::string prog(const std::string& construction) {
    return "module M; import System; import System.Threading; "
           "enum E A := 0, Neg := -5; end E; "
           "public class Program "
           "  public static method Main(): int "
           "    using var a := " + construction + "; "
           "    Console.WriteLine(a.Value); "
           "    return 0; "
           "  end Main; "
           "end Program;";
}

// True when the program is refused with one error, on the argument of the
// `head` constructor.
bool refusesArgument(const std::string& construction, const std::string& head,
                     const std::string& reason) {
    auto r = runAot(prog(construction));
    if (r.ran) return false;
    int errors = 0;
    bool found = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        ++errors;
        if (d.message.find("argument to `" + head + "` constructor") !=
                std::string::npos &&
            d.message.find(reason) != std::string::npos)
            found = true;
    }
    return found && errors == 1;
}

const char* const kNotConvertible = "not implicitly convertible";

}  // namespace

BEZEL_TEST(atomic_constructor_argument_10916,
           wider_integer_refused_spec_5_1) {
    BEZEL_EXPECT_TRUE(refusesArgument("new Atomic<int>(5000000000L)", "Atomic",
                                      kNotConvertible));
    BEZEL_EXPECT_TRUE(refusesArgument("new Atomic<int>(initial := 5000000000L)",
                                      "Atomic", kNotConvertible));
    BEZEL_EXPECT_TRUE(refusesArgument("new Atomic<byte>(300)", "Atomic",
                                      kNotConvertible));
}

BEZEL_TEST(atomic_constructor_argument_10916, atomic_integer_refused_spec_5_1) {
    BEZEL_EXPECT_TRUE(refusesArgument("new AtomicInteger<int>(5000000000L)",
                                      "AtomicInteger", kNotConvertible));
    BEZEL_EXPECT_TRUE(refusesArgument("new AtomicInteger<long>(\"abc\")",
                                      "AtomicInteger", kNotConvertible));
}

BEZEL_TEST(atomic_constructor_argument_10916,
           other_kinds_of_argument_refused_spec_5_1) {
    BEZEL_EXPECT_TRUE(refusesArgument("new Atomic<long>(\"abc\")", "Atomic",
                                      kNotConvertible));
    BEZEL_EXPECT_TRUE(
        refusesArgument("new Atomic<long>(2.5)", "Atomic", kNotConvertible));
    BEZEL_EXPECT_TRUE(
        refusesArgument("new Atomic<int>(true)", "Atomic", kNotConvertible));
    BEZEL_EXPECT_TRUE(
        refusesArgument("new Atomic<long>(E.Neg)", "Atomic", kNotConvertible));
}

// `IntPtr` is a built-in name without a declaration; it is a concrete T.
BEZEL_TEST(atomic_constructor_argument_10916, int_ptr_cell_refused_spec_5_1) {
    BEZEL_EXPECT_TRUE(
        refusesArgument("new Atomic<IntPtr>(5)", "Atomic", kNotConvertible));
}

BEZEL_TEST(atomic_constructor_argument_10916, null_literal_refused_spec_7) {
    BEZEL_EXPECT_TRUE(refusesArgument("new Atomic<int>(null)", "Atomic",
                                      "target type is non-nullable"));
}
