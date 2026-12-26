// Issues #11398 and #7235 — a local that names the value of an owned local of a
// built-in class (`StringBuilder`, `Array<T>`, `CancellationTokenSource`) was no
// borrow of it, so the alias, or a closure over it, could leave the scope of the
// owner, and the owner could be replaced under it. A chain of `StringBuilder`
// calls, which returns its receiver, had the same gap.
//
// §39.1: "A borrowed value's lifetime is the lifetime of its source"; §39.2
// freezes the source while a borrow of it has a later use. Neither asks whether
// the class is a built-in one.
#include <string>

#include "support/aot_support.hpp"
#include "support/refusal_table.hpp"
#include "test_harness.hpp"

using bezel::test::notRefused;
using bezel::test::runAotChecked;

namespace {

std::string program(const std::string& body, const std::string& members = "") {
    return R"(module M;
import System;
import System.Threading;
public class Program
)" + members + R"(
  public static method Main(): int
    )" + body + R"(
    return 0;
  end Main;
end Program;
)";
}

// A closure over the alias `d` of an owned `c`, returned.
std::string returned(const std::string& fresh, const std::string& read) {
    return program("var g := Program.Mk(); Console.WriteLine(g());",
                   "  static method Mk(): () -> int\n    using var c := " +
                       fresh + "; var d := c; return lambda() => " + read +
                       ";\n  end Mk;");
}

// The alias `d` of an owned `c`, or `value`, stored in an outer local.
std::string stored(const std::string& type, const std::string& fresh,
                   const std::string& value = "d") {
    return program("var x: " + type + "? := null; do using var c := " + fresh +
                   "; var d := c; x := " + value +
                   "; end; if x <> null then Console.WriteLine(1); end;");
}

constexpr char kArray[] = "new Array<int>(3)";
constexpr char kBuilder[] = "new StringBuilder(\"a\")";
constexpr char kSource[] = "new CancellationTokenSource()";

}  // namespace

BEZEL_TEST(builtin_class_alias_borrow_11398,
           alias_may_not_outlive_its_source_spec_39_1) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"array", returned(kArray, "d.Count")},
             {"builder", returned(kBuilder, "d.Length")},
             {"dictionary",
              returned("new Dictionary<string, int>()", "d.Count")},
             {"cancellation source",
              returned(kSource,
                       "(if d.IsCancellationRequested then 1 else 0)")}},
            "returned closure captures `d`, a borrow of `c`") +
            notRefused(
                {{"array", stored("Array<int>", kArray)},
                 {"builder", stored("StringBuilder", kBuilder)},
                 {"cancellation source",
                  stored("CancellationTokenSource", kSource)},
                 {"builder chain",
                  stored("StringBuilder", kBuilder, "c.Append(\"b\")")}},
                "borrow held by `x` would outlive its source `c`"),
        std::string());
}

BEZEL_TEST(builtin_class_alias_borrow_11398,
           live_alias_freezes_its_source_spec_39_2) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"use after the store",
              program("var c := new Array<int>(2); var b := c; "
                      "c := new Array<int>(3); Console.WriteLine(b.Count);")},
             {"use before a re-bind",
              program("var c := new Array<int>(2); var b := c; "
                      "c := new Array<int>(3); Console.WriteLine(b.Count); "
                      "b := c; Console.WriteLine(b.Count);")},
             {"use in the next iteration",
              program("var c := new Array<int>(2); var b := c; "
                      "for var i in 0..<3 do Console.WriteLine(b.Count); "
                      "b := c; c := new Array<int>(3); end;")}},
            "cannot consume `c` here: the borrow held by `b` is still live"),
        std::string());
}

// A holder re-bound to the same variable takes a fresh borrow: the use after it
// is no use of the borrow that the store ends.
BEZEL_TEST(builtin_class_alias_borrow_11398,
           rebound_alias_does_not_freeze_the_old_value_spec_39_2) {
    const auto r = runAotChecked(R"(module M;
public class I
  public N: int := 1;
end I;
public class Program
  public static method Main(): int
    var c := new I(); var b := c; var n := b.N;
    c := new I(); b := c; n := n + b.N;
    c := new I(); b := c; n := n + b.N;
    return n;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_EQ(r.exitCode, 3);
}
