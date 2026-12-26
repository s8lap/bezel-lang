// Issue #4846 — a borrow stored into an owned-state local was refused only when
// the right-hand side was a bare name or a call. A field read (#8936), an
// element, a cast or an arm was accepted, and the local freed the value that its
// owner frees again.
//
// §36.3 *State match on reassignment*: "Assigning a borrow to an owned-state
// LHS ... is rejected"; item 2: "A moved-from LHS is an owned-state LHS ... it
// requires an owned RHS"; item 3: "An explicitly-disposed LHS requires an owned
// RHS too". A `null` "assigned to an owned location ... leaves that location
// owned-currently-null" (§36.4), so it is still an owned-state LHS. A lambda's
// `owned` parameter and locals, and `??=`, are under the same rule.

#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

// `body` runs with a borrowed `k: K` and an owned `s: J` in scope.
std::string program(const std::string& body) {
    return R"(module M;
public class I
  public N: int := 7;
  destructor Console.WriteLine("dtor I"); end destructor;
end I;
public class J: I
end J;
public record R(V: Object);
public class K
  public owned F: J := new J();
  public method Get(): J => this.F;
end K;
public class Program
  static method Take(owned i: I?)
    if i is not null then i.Dispose(); end;
  end Take;
  static method Work(k: K, c: bool)
    using var s := new J();
    using var xs := new Array<J>();
    xs.Add(s);
    )" + body + R"(
  end Work;
  public static method Main(): int
    using var k := new K();
    Program.Work(k, true);
    return 0;
  end Main;
end Program;
)";
}

std::string stores(const std::string& value) {
    return program("var q: I? := new I(); q := " + value + ";");
}

}  // namespace

BEZEL_TEST(state_match_proven_borrow_4846,
           borrow_is_refused_at_an_owned_state_local_spec_36_3_item_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"owned field", stores("k.F")},
             {"element", stores("xs[0]")},
             {"cast", stores("s as I")},
             {"`if`", stores("(if c then k.F else s)")},
             {"`case`", stores("(case c of true => k.F, _ => s)")},
             {"`??`", stores("(k?.F ?? k.F)")},
             {"binding atom", stores("(var z := 1; k.F)")},
             {"in a lambda body",
              program("var g: () -> () := lambda() => do var q: I? := new I(); "
                      "q := k.F; end; g();")}},
            "is in the OWNED state and the right-hand side is a BORROW"),
        std::string());
}

BEZEL_TEST(state_match_proven_borrow_4846,
           borrow_is_refused_after_a_move_or_dispose_spec_36_3_items_2_3) {
    BEZEL_EXPECT_EQ(
        notRefused({{"moved-from, field read",
                     program("var q: I? := new I(); Take(move q); q := k.F;")},
                    {"moved-from, call",
                     program("var q: I? := new I(); Take(move q); "
                             "q := k.Get();")}},
                   "is in the MOVED-FROM state and the right-hand side is a "
                   "BORROW") +
            notRefused({{"disposed, field read",
                         program("var q := new I(); q.Dispose(); q := k.F;")},
                        {"disposed, plain name",
                         program("var b := k.F; var q: I := new I(); "
                                 "q.Dispose(); q := b;")}},
                       "is in the DISPOSED state and the right-hand side is a "
                       "BORROW"),
        std::string());
}

BEZEL_TEST(state_match_proven_borrow_4846,
           borrow_is_refused_at_an_owned_local_that_holds_null_spec_36_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"field read",
              program("var q: I? := new I(); q := null; q := k.F;")},
             {"plain name",
              program("var b := k.F; var q: I? := new I(); q := null; "
                      "q := b;")},
             {"after a first `null`",
              program("var q: I? := null; q := new I(); q := null; "
                      "q := k.F;")},
             {"`??=`",
              program("var q: I? := new I(); q := null; q ??= k.Get();")},
             {"`??=` over a possible `null`",
              program("var q: I? := null; if c then q := new I(); end; "
                      "q ??= k.F;")},
             {"in a lambda body",
              program("var g: () -> () := lambda() => do var q: I? := new I(); "
                      "q := null; q := k.F; end; g();")}},
            "cannot assign a BORROW to `q`: `q` is in the OWNED state"),
        std::string());
}

BEZEL_TEST(state_match_proven_borrow_4846,
           lambda_body_is_state_matched_after_a_move_or_dispose_spec_36_3) {
    const auto inLambda = [](const std::string& body) {
        return program("var g: () -> () := lambda() => do " + body +
                       " end; g();");
    };
    BEZEL_EXPECT_EQ(
        notRefused({{"moved-from",
                     inLambda("var q: I? := new I(); Take(move q); "
                              "q := k.F;")}},
                   "is in the MOVED-FROM state and the right-hand side is a "
                   "BORROW") +
            notRefused(
                {{"disposed, read after",
                  inLambda("var q: I := new I(); q.Dispose(); q := k.F; "
                           "Console.WriteLine(q.N);")},
                 {"disposed, plain name",
                  inLambda("var b := k.F; var q: I := new I(); q.Dispose(); "
                           "q := b; Console.WriteLine(q.N);")}},
                "is in the DISPOSED state and the right-hand side is a "
                "BORROW"),
        std::string());
}
