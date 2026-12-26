// Issue #11187 — an `OwningBuffer<T>` field took slots whose values borrow what the
// `init` function captures, and read it after its disposal.
//
// §9.7: "A borrow-bearing record value may not be stored in an instance field of a
// class", its collection bullet with it. Stdlib §4.14, *Borrow-bearing slots*: "each
// slot carries what the invocation `init(i)` carries ... so the buffer may not
// outlive what `init` captures".
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& members, const std::string& body) {
    return R"(module M;
import System;
import System.Collections;
public class C public N: int := 5; end C;
public record W(V: C?);
class Ring
  public owned S: OwningBuffer<W> := new OwningBuffer<W>(1, lambda(i) => new W(null));
  )" + members + R"(
end Ring;
public class Program
  public static method Main(): int
    using var r := new Ring();
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

std::string set(const std::string& formal, const std::string& body) {
    return program("public method Set(" + formal + ") " + body + " end Set;", "");
}

}  // namespace

BEZEL_TEST(owning_buffer_init_borrow_11187,
           field_whose_slots_borrow_is_refused_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"captured record",
              set("p: W", "S := new OwningBuffer<W>(2, lambda(i) => p);")},
             {"built from a capture",
              set("c: C", "S := new OwningBuffer<W>(2, lambda(i) => new W(c));")},
             {"through a function local",
              set("p: W", "var f := lambda(i: int) => p; S := new OwningBuffer<W>(2, f);")},
             {"function parameter",
              set("f: (int) -> W", "S := new OwningBuffer<W>(2, f);")},
             {"built from a local",
              program("", "var d := new C(); r.S := new OwningBuffer<W>(2, "
                          "lambda(i) => new W(d));")}},
            "a borrow-bearing record copied into a collection at this construction"),
        std::string{});
}

BEZEL_TEST(owning_buffer_init_borrow_11187,
           buffer_that_leaves_with_a_capture_is_refused_spec_41_1) {
    const auto made = [](const std::string& body) {
        return program("public static method Mk(): owned OwningBuffer<W> "
                       "using var d := new C(); " + body + " end Mk;",
                       "");
    };
    BEZEL_EXPECT_EQ(
        notRefused({{"returned", made("return new OwningBuffer<W>(1, lambda(i) => "
                                      "new W(d));")}},
                   "returned closure captures `d`"),
        std::string{});
    BEZEL_EXPECT_EQ(
        notRefused({{"returned local", made("var b := new OwningBuffer<W>(1, lambda(i) "
                                            "=> new W(d)); return b;")}},
                   "returned collection holds a borrow of `d`"),
        std::string{});
}
