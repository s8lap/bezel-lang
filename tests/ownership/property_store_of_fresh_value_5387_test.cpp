// Issue #5387 — a freshly made owned value was accepted at a property that does not
// take it, and the object then held a disposed value or nothing owned it.
//
// §39.1, *Property stores of a borrow-carrying value*: an assignment to an instance
// property whose setter is not `set(owned)` is judged "as a store of that value into a
// non-`owned` field of the receiver, whatever form the property is declared in", so
// "a freshly-produced owned value" is rejected.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
public class R
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public static method Mk(n: int): owned R => new R(n);
end R;
)" + members + R"(
public class Program
  public static method Main(): int
    using var h := new H(); )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

}  // namespace

BEZEL_TEST(property_store_of_fresh_value_5387,
           fresh_value_is_refused_whatever_the_accessor_form_spec_39_1) {
    const std::string block =
        "private _p: R?; public property P: R? get => _p; set => _p := value; end P;";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"auto-property", program("h.P := new R(1);",
                                       "public class H public property P: R?; end H;")},
             {"block setter",
              program("h.P := new R(1);", "public class H " + block + " end H;")},
             {"owned result",
              program("h.P := R.Mk(1);", "public class H " + block + " end H;")},
             {"moved local", program("var a := new R(1); h.P := move a;",
                                     "public class H " + block + " end H;")},
             {"selected value", program("h.P := (if h.P = null then new R(1) else R.Mk(2));",
                                        "public class H " + block + " end H;")},
             {"bare name", program("h.Go();",
                                   "public class H " + block +
                                       " public method Go() P := new R(1); end Go; end H;")},
             {"interface",
              program("var i: I := h; i.P := new R(1);",
                      "public interface I property P: R? get; set; end P; end I; "
                      "public class H: I " + block + " end H;")},
             {"virtual",
              program("h.P := new R(1);",
                      "public class H private _p: R?; public virtual property P: R? "
                      "get => _p; set => _p := value; end P; end H;")},
             {"generic",
              program("using var g := new G<R>(); g.P := new R(1);",
                      "public class H end H; public class G<T> private _p: T?; public "
                      "property P: T? get => _p; set => _p := value; end P; end G;")}},
            "cannot be stored through the property `P`"),
        std::string{});
}

// §23.4: an indexer's plain setter borrows `value`, so the caller still owns a fresh
// one, "disposed at the end of the full expression" (§37.6).
BEZEL_TEST(property_store_of_fresh_value_5387,
           fresh_value_at_a_plain_indexer_is_disposed_once_spec_37_6) {
    const std::string setter =
        "property this[k: int]: R get => _v!; set => do Sum := Sum + value.N; end; end;";
    std::string wrong;
    for (const auto& [members, declare] :
         {std::pair<std::string, std::string>{
              "public class H private _v: R?; public Sum: int; public " + setter + " end H;",
              ""},
          {"public interface I property [k: int]: R get; set; end; end I; public class H: I "
           "private _v: R?; public Sum: int; public " + setter + " end H;",
           "var i: I := h; "},
          {"public abstract class A public abstract property this[k: int]: R get; set; end; "
           "end A; public class H: A private _v: R?; public Sum: int; public override " +
               setter + " end H;",
           "var i: A := h; "}}) {
        const auto r = bezel::test::runAotChecked(program(
            declare + "for var k in 0..<50 do " + (declare.empty() ? "h" : "i") +
                "[0] := new R(k); end; Console.WriteLine(h.Sum);",
            members));
        if (r.exitCode != 0 || r.stdoutText != "1225\n")
            wrong += members + " " + r.stdoutText + "; ";
    }
    // §38.3: a null result holds nothing to dispose.
    const auto r = bezel::test::runAotChecked(program(
        "for var k in 0..<50 do h[0] := F.Find(k); end; Console.WriteLine(h.Sum);",
        "public class F public static method Find(n: int): owned R? if n mod 2 = 0 then "
        "return null; end; return new R(n); end Find; end F; "
        "public class H public Sum: int; public property this[k: int]: R? get => null; "
        "set => do if value <> null then Sum := Sum + value!.N; end; end; end; end H;"));
    if (r.exitCode != 0 || r.stdoutText != "625\n") wrong += "null " + r.stdoutText;
    BEZEL_EXPECT_EQ(wrong, std::string{});
}
