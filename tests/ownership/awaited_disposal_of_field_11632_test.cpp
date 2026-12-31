// Issue #11632 — a read of a field after `await F.DisposeAsync();`, in each spelling of the
// disposal.
//
// §39.3 *Use after a dominating field write*, v0.388: "An `await` whose operand is the
// disposal's own `DisposeAsync()` call belongs to the disposal", and "Any of K3.9's spellings
// counts".
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body) {
    return R"(module M;
import System;
import System.Threading.Tasks;
public class R: IAsyncDisposable
  public N: int := 1;
  public async method DisposeAsync(): Task
    await Task.Delay(1);
    N := -7;
  end DisposeAsync;
end R;
public class H
  private owned F: R := new R();
  private owned Q: R? := new R();
  private K: int := 0;
  public async method Go(c: bool): Task<int>
    )" + body + R"(
    return K;
  end Go;
end H;
public class Program
  public static method Main()
    using var h := new H();
    Console.WriteLine(h.Go(true).Result);
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(awaited_disposal_of_field_11632, read_after_the_disposal_is_refused_spec_39_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"awaited", program("await F.DisposeAsync(); K := F.N;")},
             {"in both arms", program("if c then await F.DisposeAsync(); else F.Dispose(); end; "
                                      "K := F.N;")},
             {"task in a local", program("var t := F.DisposeAsync(); K := F.N; await t;")},
             {"null test after the task of a nullable field",
              program("var t := Q!.DisposeAsync(); if Q = null then K := 1; end; await t;")}},
            "is disposed on every path to this read"),
        std::string{});
}
