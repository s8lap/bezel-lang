// Issue #11006 — a scoped callback may be stored in an object that an `owned` field of
// `this` holds, because the end of `this` ends that object. A `static owned` field was
// taken for such a field: the stored callback ran after the object it captures was gone.
//
// §40.1: form 3 is a call "directly assigned to (or initializes) an `owned` field of
// `this`". A static field belongs to the type and lives as long as the process.
#include <string>

#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& store) {
    return R"(module P;
import System.Threading.Tasks;
public class K
  private static owned _t: Task? := null;
  private _n: int := 5;
  public static async method RunA(tok: Task, scoped h: () -> ()): owned Task
    await tok;
    h();
  end RunA;
  public method Hit() _n := _n + 1; Console.WriteLine(_n); end Hit;
  public method M(t: Task) )" + store + R"( end M;
  public static async method Wait(): Task if _t <> null then await _t!; end; end Wait;
end K;
public class Program
  public static async method Main(): Task
    using var tcs := new TaskCompletionSource<int>();
    do
      using var k := new K();
      k.M(tcs.Task);
    end;
    tcs.SetResult(1);
    await K.Wait();
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(static_owned_field_is_no_bound_11006,
           callback_over_this_stored_in_a_static_field_is_refused_spec_40_1) {
    BEZEL_EXPECT_EQ(
        notRefused({{"lambda", program("_t := K.RunA(t, lambda() => this.Hit());")},
                    {"qualified field", program("K._t := K.RunA(t, lambda() => this.Hit());")},
                    {"method reference", program("_t := K.RunA(t, this.Hit);")}},
                   "the call's bounding object does not resolve"),
        std::string());
}
