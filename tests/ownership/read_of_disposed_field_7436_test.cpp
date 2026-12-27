// Issue #7436 — `F.Dispose(); use(F.N);` was accepted, and the read reached a dead object.
//
// §39.3 *Use after a dominating field write*: a use of a local that borrows the field is an
// error there, "and so is a read of `r.f` itself after an explicit `r.f.Dispose()` or
// `r.f.DisposeAsync()` that dominates it in the same window".
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  destructor N := -9; end destructor;
end R;
public class H
  private owned F: R := new R(1);
  private owned Q: R? := new R(2);
  private K: int := 0;
  public method Go(c: bool): int
    )" + body + R"(
    return K;
  end Go;
end H;
public class Program
  public static method Main(): int
    using var h := new H();
    return h.Go(true);
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(read_of_disposed_field_7436, dominated_read_is_refused_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused({{"implicit this", program("F.Dispose(); K := F.N;")},
                    {"written this", program("this.F.Dispose(); K := F.N;")},
                    {"nullable", program("Q!.Dispose(); K := Q!.N;")},
                    {"argument", program("F.Dispose(); Console.WriteLine(F.N);")},
                    {"after an inert store", program("F.Dispose(); K := 3; K := this.F.N;")},
                    {"in a branch", program("F.Dispose(); if c then K := F.N; end;")},
                    {"after a second disposal", program("F.Dispose(); F.Dispose(); K := F.N;")}},
                   "after the explicit disposal of"),
        std::string{});
}
