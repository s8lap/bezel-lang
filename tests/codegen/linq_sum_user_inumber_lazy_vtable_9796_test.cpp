// fix #9796 (stdlib §5.1, spec §11.8 / §14.2 *Interface conformance* rule 2,
// v0.360): the no-selector `Sum(): owned T` over a LAZY receiver
// (`a.Where(..).Sum()`) or a VTABLE-BACKED `IEnumerable<Money>` whose element
// is a USER record conforming to `INumber<Money>` is typed `Money` -- as the
// concrete `Array<Money>.Sum()` has been since #8223 -- not `int`.
//
// MEASURED on the base (r30-c1 @ 084f94eda), the issue's probe: both
// `w.ToString()` and `.Cents` on the lazy / vtable result failed to resolve or
// printed an int, because sema typed the call `int` (the #9561 gate admitted the
// record but the arms fell to the `int` default).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

const char* kMoney =
    "module M;\n"
    "public record Money(Cents: int): INumber<Money>\n"
    "  public static method Zero(): Money => new Money(0);\n"
    "  public static method One(): Money => new Money(1);\n"
    "  public static method operator +(a: Money, b: Money): Money =>"
    " new Money(a.Cents + b.Cents);\n"
    "  public static method operator -(a: Money, b: Money): Money =>"
    " new Money(a.Cents - b.Cents);\n"
    "  public static method operator *(a: Money, b: Money): Money =>"
    " new Money(a.Cents * b.Cents);\n"
    "  public static method operator /(a: Money, b: Money): Money =>"
    " new Money(a.Cents / b.Cents);\n"
    "  public static method operator <(a: Money, b: Money): bool =>"
    " a.Cents < b.Cents;\n"
    "  public static method operator >(a: Money, b: Money): bool =>"
    " a.Cents > b.Cents;\n"
    "  public static method operator <=(a: Money, b: Money): bool =>"
    " a.Cents <= b.Cents;\n"
    "  public static method operator >=(a: Money, b: Money): bool =>"
    " a.Cents >= b.Cents;\n"
    "end Money;\n";

std::string program(const std::string& body) {
    return std::string(kMoney) +
           "public class Program\n"
           "  public static method Main()\n"
           "    var a := new Array<Money>();\n"
           "    a.Add(new Money(1)); a.Add(new Money(2)); a.Add(new Money(4));\n" +
           body +
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

BEZEL_TEST(codegen_linq_sum_user_inumber_lazy_vtable_9796,
           lazy_receiver_sums_to_the_record_spec_5_1) {
    JitResult r = runAotChecked(program(
        "    var w := a.Where(lambda(x) => x.Cents > 1).Sum();\n"
        "    Console.WriteLine(w.Cents);\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n");
}

BEZEL_TEST(codegen_linq_sum_user_inumber_lazy_vtable_9796,
           vtable_receiver_sums_to_the_record_spec_5_1) {
    JitResult r = runAotChecked(program(
        "    var e: IEnumerable<Money> := a;\n"
        "    var z := e.Sum();\n"
        "    Console.WriteLine(z.Cents);\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}

BEZEL_TEST(codegen_linq_sum_user_inumber_lazy_vtable_9796,
           lazy_and_vtable_sum_loop_200x_no_leak) {
    JitResult r = runAotChecked(program(
        "    var e: IEnumerable<Money> := a;\n"
        "    var t := 0;\n"
        "    for var i in 1..200 do\n"
        "      t := t + a.Where(lambda(x) => x.Cents > 0).Sum().Cents;\n"
        "      t := t + e.Sum().Cents;\n"
        "    end;\n"
        "    Console.WriteLine(t);\n"));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "2800\n");
}

// Control (base-green): the primitive folds are unchanged on both receivers.
BEZEL_TEST(codegen_linq_sum_user_inumber_lazy_vtable_9796,
           primitive_sums_unchanged_control) {
    JitResult r = runAotChecked(
        "module M;\n"
        "public class Program\n"
        "  public static method Main()\n"
        "    var a := new Array<long>(); a.Add(3000000000L); a.Add(6000000000L);\n"
        "    var e: IEnumerable<long> := a;\n"
        "    Console.WriteLine(a.Where(lambda(x) => true).Sum());\n"
        "    Console.WriteLine(e.Sum());\n"
        "  end Main;\n"
        "end Program;\n");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "9000000000\n9000000000\n");
}
