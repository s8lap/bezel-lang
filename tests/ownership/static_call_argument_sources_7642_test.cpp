// Issue #7642 — `k := C.Id(s)` over a `static method Id(b: StringBuilder):
// StringBuilder => b` was no borrow of `s`, so `k` could outlive it.
//
// §36.6: a static method declared without `owned` lends its result, "whose
// sources are what each plain argument contributes" (§36.5). The declaration is
// legal, so the error belongs to the caller.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

// `value` stored in an outer `k`, in a block that owns a builder `s`.
std::string stored(const std::string& value) {
    return R"(module M;
public class Program
  static method Id(b: StringBuilder): StringBuilder => b;
  static method Pick(a: StringBuilder, b: StringBuilder, c: bool): StringBuilder
    => (if c then a else b);
  public static method Main(): int
    using var z := new StringBuilder("z");
    var k: StringBuilder? := null;
    do
      using var s := new StringBuilder("a");
      k := )" + value + R"(;
    end;
    if k <> null then Console.WriteLine(k.Length); end;
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(static_call_argument_sources_7642,
           result_borrows_from_each_plain_argument_spec_36_5) {
    BEZEL_EXPECT_EQ(
        notRefused({{"only argument", stored("Id(s)")},
                    {"nested call", stored("Id(Id(s))")},
                    {"builder chain argument", stored("Id(s.Append(\"b\"))")},
                    {"second argument", stored("Pick(z, s, false)")},
                    {"named arguments", stored("Pick(c := false, b := s, a := z)")}},
                   "borrow held by `k` would outlive its source `s`"),
        std::string());
}
