// Issue #11055 — `Dispose()` was accepted on `(move k.G)`, on
// `(if c then a else b)` and on `(a ?? b)!` over borrows.
//
// §28.6 *Who may call `Dispose()`* (v0.368) requires a receiver the disposer
// owns. A property read is not a place, so `move` cannot take the value
// (§28.8.1), and a join of borrows is a borrow (§28.3).
//
// On the base every program below is accepted; the `Task` one hangs at its end.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The labels of the programs that are not refused, or are refused with an
// error that does not carry `needle`: empty when every program is refused so.
std::string notRefused(
    const std::vector<std::pair<std::string, std::string>>& programs,
    const std::string& needle) {
    std::string out;
    for (const auto& [label, source] : programs) {
        const auto r = runAot(source);
        int errors = 0;
        int matched = 0;
        for (const auto& d : r.diagnostics.diagnostics()) {
            if (d.severity != bezel::Severity::Error) continue;
            ++errors;
            matched += d.message.find(needle) != std::string::npos;
        }
        if (errors == 0 || matched != errors) out += label + "; ";
    }
    return out;
}

// `body` is Main's statement list, with `k` and `c` in scope.
std::string program(const std::string& body) {
    return "module M; "
           "import System.Collections.Generic; "
           "import System.Threading; "
           "public class I "
           "  public N: int := 7; "
           "end I; "
           "public class K "
           "  public owned F: I := new I(); "
           "  public property G: I => this.F; "
           "end K; "
           "public class Program "
           "  public static method Main(): int "
           "    using var k := new K(); "
           "    var c := k.G.N = 7; " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

BEZEL_TEST(dispose_moved_or_joined_borrow_11055,
           moved_property_read_is_refused_spec_28_6) {
    BEZEL_EXPECT_EQ(
        notRefused({{".", program("(move k.G).Dispose(); ")},
                    {"?.", program("(move k.G)?.Dispose(); ")},
                    {"arm", program("(if c then move k.G else new I())"
                                    ".Dispose(); ")}},
                   "`move` is not admitted on a property"),
        "");
}

BEZEL_TEST(dispose_moved_or_joined_borrow_11055,
           join_of_borrows_is_refused_spec_28_6) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"if", program("(if c then k.G else k.G).Dispose(); ")},
             {"??", program("using var i := new I(); "
                            "using var l := new LinkedList<I>(); "
                            "l.AddLast(i); "
                            "(l.First ?? l.Last)!.Dispose(); ")},
             {"task", program("using var s := new TaskCompletionSource<int>(); "
                              "s.SetResult(1); "
                              "(if c then s.Task else s.Task).Dispose(); ")}},
            "cannot call `Dispose()` on a getter result"),
        "");
}
