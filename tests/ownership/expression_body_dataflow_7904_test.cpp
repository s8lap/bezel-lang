// Issues #7904, #8812, #11180, #11278 and #9273 — the ownership rules did not
// run on an expression body, so a program that its block-bodied twin refuses was
// accepted and freed a value twice, or read it after it was freed.
//
// §22.2: a method with the body `=> E` is the method whose body is `return E;`,
// or `E;` when it returns nothing. No rule of §36 to §39 names a body form. The
// same holds for a store in the body of a lambda (#9273).

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& member) {
    return R"(module M;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
record Entry(V: I, Cost: int);
public record Bx<T>(V: T);
public class X
  public owned C: I := new I();
  private owned _own: OwningArray<I> := new OwningArray<I>();
  private owned _map: OwningDictionary<int, I> := new OwningDictionary<int, I>();
  private owned _open: Array<Entry> := [];
  static method Kill(owned i: I): int => i.N;
  static method Kills(owned a: Array<int>): int => a.Count;
  static method Call(f: () -> int): int => f();
  )" + member + R"(
end X;
public class Program
  public static method Main(): int
    using var x := new X();
    return 0;
  end Main;
end Program;
)";
}

constexpr char kArgument[] =
    "a borrow cannot be passed where an `owned` value is required";

}  // namespace

BEZEL_TEST(expression_body_dataflow_7904,
           borrow_is_refused_at_an_owned_argument_spec_22_2_36_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"parameter", program("public method T(p: I): int => Kill(p);")},
             {"static method",
              program("public static method T(p: I): int => Kill(p);")},
             {"nested in an operator",
              program("public method T(p: I): int => 1 + Kill(p);")},
             {"collection parameter",
              program("public method T(a: Array<int>): int => Kills(a);")},
             {"no result", program("public method T(p: I) => _own.Add(p);")}},
            kArgument),
        std::string());
}

BEZEL_TEST(expression_body_dataflow_7904,
           use_after_move_is_refused_spec_22_2_38_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"parameter",
              program("public method T(owned p: I): int => "
                      "Kill(move p) + Kill(move p);")},
             {"local of a lambda in the body",
              program("public method T(): int => Call(lambda() => do "
                      "var i := new I(); var n := Kill(move i); "
                      "return n + i.N; end);")}},
            "was already moved out at this point"),
        std::string());
}

BEZEL_TEST(expression_body_dataflow_7904,
           moved_out_field_must_be_restored_spec_22_2) {
    BEZEL_EXPECT_EQ(
        notRefused({{"argument",
                     program("public method T(): int => Kill(move this.C);")}},
                   "field `C` left in moved-from state at method exit"),
        std::string());
}

BEZEL_TEST(expression_body_dataflow_7904,
           borrow_bearing_record_store_is_refused_spec_22_2_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused({{"`Add` on a field",
                     program("public method T(p: I) => "
                             "_open.Add(new Entry(p, 1));")}},
                   "§9.7"),
        std::string());
}

BEZEL_TEST(expression_body_dataflow_7904,
           borrow_is_refused_at_an_owning_slot_in_a_lambda_spec_36_3) {
    const auto stores = [](const std::string& body) {
        return program("public method T(p: I): int\n    var f := lambda(): int "
                       "=> do " + body + " return 0; end;\n    return f();\n"
                       "  end T;");
    };
    BEZEL_EXPECT_EQ(
        notRefused({{"dictionary slot", stores("_map[1] := p;")},
                    {"array slot", stores("_own[0] := p;")},
                    {"array slot, field read",
                     stores("_own[0] := this.C;")}},
                   kArgument),
        std::string());
}

// A type parameter has no `where` clause to say what it is, so the borrow shows
// at the call that gives it a class (§9.7, checked at each instantiation).
BEZEL_TEST(expression_body_dataflow_7904,
           record_borrowing_an_owned_type_parameter_is_refused_spec_9_7) {
    const auto wrapped = [](const std::string& body) {
        return program("static method Wrap<T>(owned a: T): Bx<T> " + body +
                       "\n  public method T(): int => "
                       "Wrap<I>(new I()).V.N + Wrap<int>(1).V;");
    };
    BEZEL_EXPECT_EQ(
        notRefused({{"expression body", wrapped("=> new Bx<T>(a);")},
                    {"block body", wrapped("return new Bx<T>(a); end Wrap;")}},
                   "`Wrap` returns a record that borrows its `owned` parameter `a`"),
        std::string());
}
