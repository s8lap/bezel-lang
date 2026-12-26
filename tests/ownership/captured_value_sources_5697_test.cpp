// Issue #5697 — a closure over a record, a choice, a span or a class alias took
// the local for its own source. The object that the local views could be freed
// while the closure, or a value it returned, was still in use.
//
// §39.1, provenance clause 1: a captured value that holds borrows contributes
// "the sources of the borrows it carries". Clause 4: the result of a function
// value carries what the value captures.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& member, const std::string& body) {
    return R"(module M;
import System.Threading;
public class C
  public X: int := 5;
  public async method Later(f: () -> int): Task<int>
    await Task.Delay(1);
    return f();
  end Later;
  public method Each(f: () -> int): IEnumerable<int>
    yield return f();
  end Each;
end C;
public record W(V: C?)
  public method Show(): int => V!.X;
end W;
public choice Q A(v: C?), E; end Q;
public class G
  private scoped _f: () -> int;
  public constructor(scoped f: () -> int) _f := f; end constructor;
  public method Run(): int => _f();
end G;
public class P
  )" + member + R"(
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end P;
)";
}

std::string returns(const std::string& type, const std::string& body) {
    return program("static method Mk(h: C): " + type + " var c := new C(); " +
                       body + " end Mk;",
                   "");
}

// `$NAME` is freed while `g` holds a closure over what views it.
std::string stored(const std::string& locals, const std::string& closure) {
    return program("", locals + " using var g := new G(" + closure +
                           "); c.Dispose(); Console.WriteLine(g.Run());");
}

}  // namespace

BEZEL_TEST(captured_value_sources_5697, invocation_result_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"record", returns("W", "var w := new W(c); var f := lambda() => w; "
                                     "return f();")},
             {"choice", returns("Q", "var w := Q.A(c); var f := lambda() => w; "
                                     "return f();")}},
            "carries a borrow of `c` whose source is disposed at scope end") +
            notRefused(
                {{"span",
                  program("static method Mk(): ArraySpan<int> var c: Array<int> := "
                          "[1]; var w := c.AsSpan(); var f := lambda() => w; "
                          "return f(); end Mk;",
                          "")}},
                "returned span views `c`") +
            notRefused(
                {{"outer local",
                  program("", "var o := new W(null); do var c := new C(); var w := "
                              "new W(c); var f := lambda() => w; o := f(); end; "
                              "Console.WriteLine(o.V!.X);")}},
                "carries a borrow of `c`, which is disposed first"),
        std::string());
}

BEZEL_TEST(captured_value_sources_5697, frame_over_a_captured_record_spec_39_4) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"task", returns("Task<int>", "var w := new W(c); return "
                                           "h.Later(lambda(): int => w.V!.X);")},
             {"iterator", returns("IEnumerable<int>",
                                  "var w := new W(c); return "
                                  "h.Each(lambda(): int => w.V!.X);")}},
            "a deferred-activation call whose function-typed argument"),
        std::string());
}

BEZEL_TEST(captured_value_sources_5697, scoped_holder_freezes_the_source_spec_40_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"record", stored("var c := new C(); var w := new W(c);",
                               "lambda(): int => w.V!.X")},
             {"method reference",
              stored("var c := new C(); var w := new W(c);", "w.Show")},
             {"span", stored("var c: Array<int> := [1]; var w := c.AsSpan();",
                             "lambda(): int => w[0]")},
             {"class alias", stored("var c := new C(); var w := c;",
                                    "lambda(): int => w.X")},
             {"alias of an alias",
              stored("var c := new C(); var v := c; var w := v;",
                     "lambda(): int => w.X")}},
            "cannot dispose `c`: it is captured by a callback") +
            notRefused(
                {{"parameter of a class-bounded type",
                  program("static method Mk<T>(t: T): owned G where T: class "
                          "return new G(lambda(): int => t.ToString().Length); "
                          "end Mk;",
                          "")}},
                "a capture-bearing closure is not admitted here"),
        std::string());
}

// The value may be a local, or a member of a local that holds it.
BEZEL_TEST(captured_value_sources_5697, invocation_of_a_held_value_spec_39_1) {
    const auto held = [](const std::string& body) {
        return R"(module M;
public class C public X: int := 5; end C;
public record W(V: C?);
public choice Q A(v: C), B; end Q;
public class Hf
  public scoped Fn: () -> W;
  public constructor(scoped f: () -> W) Fn := f; end constructor;
end Hf;
public class Program
  static method F(): )" + body + R"( end F;
  public static method Main(): int
    var r := F();
    return 0;
  end Main;
end Program;
)";
    };
    const std::string lambda = "W var c := new C(); var f := lambda(): W => new W(c); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"held result", held(lambda + "var r := f(); return r;")},
             {"held choice",
              held("Q var c := new C(); var f := lambda(): Q => Q.A(c); "
                   "var r := f(); return r;")},
             {"through another lambda",
              held(lambda + "var g := lambda(): W => f(); var r := g(); return r;")}},
            "borrow of `c`"),
        std::string());
    BEZEL_EXPECT_EQ(
        notRefused({{"function field",
                     held("W var c := new C(); using var h := new Hf(lambda(): W => "
                          "new W(c)); return h.Fn();")}},
                   "borrow of `h`"),
        std::string());
}
