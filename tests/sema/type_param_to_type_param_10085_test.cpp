// Regression tests for issue #10085 — after #8808, a value of ONE type
// parameter was still accepted at a DIFFERENT type parameter in two positions:
// a lambda body's returned value at a declared return type `() -> U`, and a
// return-position collection-literal element at `owned Array<U>`.
//
// §5.1 (v0.361): the implicit reference conversions are a CLOSED list with no
// `T` to `U` row (identity covers a type parameter only at itself; `where T: U`
// is the one relation, §14.2 *Type-parameter bounds*), and §3.6 rule 2 checks a
// generic body once under the weakest assumption its constraints establish.
// Each program is a compile error at the declaration, with #8808's wording
// ("the type parameter `T` is not implicitly convertible to the type
// parameter `U`"), reported ONCE.
//
// Cite: spec §5.1, §14.2, §3.6 rule 2, v0.361.

#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <regex>
#include <sstream>
#include <string>

using bezel::test::runAot;

namespace {

// Count the diagnostics carrying #8808's wording for `T` at `U`, and return
// the `line:col` of the first.
void expectOneTToU(const std::string& program, const char* lineCol) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(r.ran);
    static const std::regex kLoc(R"(^[^:]*:(\d+:\d+): (.*)$)");
    std::size_t n = 0;
    std::string where;
    for (const auto& d : r.diagnostics.diagnostics()) {
        std::istringstream in(d.message);
        std::string text;
        while (std::getline(in, text)) {
            std::smatch m;
            if (!std::regex_match(text, m, kLoc)) continue;
            if (m[2].str().find("the type parameter `T` is not implicitly "
                                "convertible to the type parameter `U`") ==
                std::string::npos)
                continue;
            if (n++ == 0) where = m[1].str();
        }
    }
    BEZEL_EXPECT_EQ(n, std::size_t(1));
    BEZEL_EXPECT_EQ(where, std::string(lineCol));
}

}  // namespace

// The lambda body's returned value `t` (T) at the declared `() -> U`.
BEZEL_TEST(type_param_to_type_param_10085, lambda_return_rejected_spec_5_1) {
    expectOneTToU(
        R"BZ(module M;
public class Util
  public static method G<T, U>(t: T): () -> U => lambda() => t;
end Util;
public class Program
  public static method Main() end Main;
end Program;
)BZ",
        "3:62");
}

// A return-position collection-literal element `t` (T) at `Array<U>`.
BEZEL_TEST(type_param_to_type_param_10085, return_literal_element_rejected_spec_5_1) {
    expectOneTToU(
        R"BZ(module M;
public class Util
  public static method F<T, U>(t: T): owned Array<U> => [t];
end Util;
public class Program
  public static method Main() end Main;
end Program;
)BZ",
        "3:58");
}
