// Issue #11183 — a `CancellationToken` was no borrow of its source, so a class
// field, a returned token or an outer local could outlive the
// `CancellationTokenSource` and read freed memory.
//
// §9.7: the rules for borrow-bearing records hold "for spans and
// `CancellationToken`s alike", except at an `async` signature and in a local
// across a suspension (§30.1, §30.8), which keep the source alive.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& member, const std::string& body) {
    return R"(module M;
import System.Threading;
public class H
  public F: CancellationToken := CancellationToken.None;
end H;
public class Program
  )" + member + R"(
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(cancellation_token_borrow_11183,
           issue_repro_constructor_stores_a_token_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"constructor", R"(module M;
import System.Threading;
public class Worker
  private _ct: CancellationToken;
  public constructor(ct: CancellationToken) _ct := ct; end constructor;
  public method Stop(): bool => _ct.IsCancellationRequested;
end Worker;
public class Program
  static method Make(): owned Worker
    using var s := new CancellationTokenSource();
    return new Worker(s.Token);
  end Make;
  public static method Main(): int
    using var w := Make();
    Console.WriteLine(w.Stop());
    return 0;
  end Main;
end Program;
)"},
             {"assignment",
              program("", "using var s := new CancellationTokenSource(); "
                          "using var h := new H(); h.F := s.Token;")}},
            "may not be stored in an instance field of a class"),
        std::string());
}

BEZEL_TEST(cancellation_token_borrow_11183, returned_token_spec_9_7) {
    const std::string make = "static method Mk(): CancellationToken using var s := "
                             "new CancellationTokenSource(); ";
    BEZEL_EXPECT_EQ(
        notRefused({{"projection", program(make + "return s.Token; end Mk;", "")},
                    {"holder", program(make + "var t := s.Token; return t; end Mk;",
                                       "")}},
                   "a borrow of `s` whose source is disposed at scope end"),
        std::string());
}

BEZEL_TEST(cancellation_token_borrow_11183, outer_token_spec_9_7) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"local", program("", "var t := CancellationToken.None; do using var s "
                                   ":= new CancellationTokenSource(); t := s.Token; "
                                   "end; Console.WriteLine(t.IsCancellationRequested"
                                   ");")}},
            "carries a borrow of `s`, which is disposed first"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"dictionary slot",
              program("", "var d := new Dictionary<int, CancellationToken>(); do "
                          "using var s := new CancellationTokenSource(); "
                          "d[1] := s.Token; end;")},
             {"out parameter",
              program("static method Mk(out t: CancellationToken) using var s := new "
                      "CancellationTokenSource(); t := s.Token; end Mk;",
                      "")}},
            "borrow of `s`"),
        std::string());
}
