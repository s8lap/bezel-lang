// Regression tests for #10818 (§8.3, v0.363): an `Object`-typed RECEIVER's
// `.Equals(foreign)` ran the class's own-typed `Equals` body with an argument
// that is not a `C`.
//
// The class's `Object`-slot thunk (vtable slot 4, `emitClassEqualsThunkBody`)
// forwards the slot's argument to the user's own-typed `Equals(other: C)`
// RAW — it makes no runtime type test of its own — so §8.3's rule ("Through
// the slot an argument that is not a `C`, `null` included, compares unequal
// without the body running, so a `C?`- or `Object?`-typed argument reaches the
// member the same way") was not made on that path. The body then read a field
// of an unrelated object — and dereferenced `null`.
//
// The issue's own repro is row 1. The FOREIGN object holds the SAME field
// value as the receiver's, so a thunk that runs the body on it answers
// `true`: the wrong answer is visible, not a crash.
//
// The `Object`-typed RECEIVER is the only route to the slot that this
// compiler admits for this shape: the `Object`-typed ARGUMENT of the same
// call is still refused at §5.1 (the argument-side sibling of this fix,
// #10619, is not on this tree).
//
// Rows loop 200x on the checked oracle: the class instances are heap objects
// whose release the row's leak check rides on.

#include <string>
#include <vector>

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

// `C` declares the own-typed `Equals` that fills the `Object` slot (§8.3:
// "On a class, an `Equals` whose one parameter is the declaring class's own
// type, `C` or `C?` ... is the `Object` slot's implementation"). `Other` is a
// class with no relation to it — a foreign argument.
const char* kClasses =
    "module M;\n"
    "public class C\n"
    "  public constructor(x: int) X := x; end constructor;\n"
    "  public property X: int;\n"
    "  public method Equals(other: C): bool return X = other.X; end Equals;\n"
    "  public override method GetHashCode(): int return X; end GetHashCode;\n"
    "end C;\n"
    "public class Other\n"
    "  public constructor(x: int) X := x; end constructor;\n"
    "  public property X: int;\n"
    "end Other;\n";

// `checks` is a list of bool expressions; the program counts, over 200
// iterations, how often each is true and prints the counters space-separated.
std::string countingProg(const std::string& setup,
                         const std::vector<std::string>& checks) {
    std::string s = std::string(kClasses) +
                    "public class Program\n"
                    "  public static method Main(): int\n";
    for (std::size_t i = 0; i < checks.size(); ++i)
        s += "    var n" + std::to_string(i) + " := 0;\n";
    s += "    for var j in 0..<200 do\n" + setup;
    for (std::size_t i = 0; i < checks.size(); ++i)
        s += "      n" + std::to_string(i) + " := n" + std::to_string(i) +
             " + (if " + checks[i] + " then 1 else 0);\n";
    s += "    end for;\n    Console.WriteLine(";
    for (std::size_t i = 0; i < checks.size(); ++i)
        s += std::string(i ? " + \" \" + " : "") + "n" + std::to_string(i) +
             ".ToString()";
    s += ");\n    return 0;\n  end Main;\nend Program;\n";
    return s;
}

}  // namespace

// #10818 / §8.3: through the slot an argument that is not a `C` compares
// unequal WITHOUT the body running. The foreign object holds the same value as
// the receiver's, so the pre-fix thunk — which ran the body on it — answered
// `true` (the counters read "200 200"); the same-class argument still reaches
// the body and answers `true`.
BEZEL_TEST(object_slot_equals_foreign_argument_8_3_10818,
           class_object_equals_foreign_argument_is_unequal) {
    JitResult r = runAotChecked(countingProg(
        "      var o: Object := new C(1);\n"
        "      var foreign: Object := new Other(1);\n"
        "      var same: Object := new C(1);\n",
        {"o.Equals(foreign)", "o.Equals(same)"}));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0 200\n"));
}

// #10818 / §8.3: the same rule for the `null` argument — "an argument that is
// not a `C`, `null` included, compares unequal without the body running". The
// pre-fix thunk forwarded `null` to the body, which dereferenced it (the
// program died with SIGSEGV).
BEZEL_TEST(object_slot_equals_foreign_argument_8_3_10818,
           class_object_equals_null_argument_is_unequal) {
    JitResult r = runAotChecked(countingProg(
        "      var o: Object := new C(1);\n",
        {"o.Equals(null)"}));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("0\n"));
}
