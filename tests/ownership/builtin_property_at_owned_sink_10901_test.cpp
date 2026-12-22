// Issue #10901 — a read of a property the STANDARD LIBRARY declares was accepted
// where an `owned` value is consumed, so the value got a second owner.
//
// §28.3's producers table (v0.366) makes a property read a borrow, whoever
// declares the property, and §28.8 refuses a borrow at an `owned` sink. The
// classifier (`MethodOwnership::ownedArgSourceIsBorrow`) looked for a
// `PropertySymbol`, which a built-in property does not have, and only for the
// `.` spelling. It now asks `isPropertyRead`, for `obj.P`, `obj?.P`, the bare
// `P` and `T.P`.
//
// #9329 is the static case: `Console.In` at an `owned` TextReader parameter.
//
// On the base every program below is accepted.

#include <string>
#include <utility>
#include <vector>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The labels of the programs that are not refused with exactly one error that
// carries `needle`: empty when every program is.
std::string notRefused(
    const std::vector<std::pair<std::string, std::string>>& programs,
    const std::string& needle) {
    std::string out;
    for (const auto& [label, source] : programs) {
        const auto r = runAot(source);
        int errors = 0;
        bool matched = false;
        for (const auto& d : r.diagnostics.diagnostics()) {
            if (d.severity != bezel::Severity::Error) continue;
            ++errors;
            matched |= d.message.find(needle) != std::string::npos;
        }
        if (errors != 1 || !matched) out += label + "; ";
    }
    return out;
}

constexpr char kBorrowPassed[] =
    "a borrow cannot be passed where an `owned` value is required";
constexpr char kBorrowReturned[] =
    "a borrow cannot be returned as an `owned` value";

constexpr char kChainSink[] =
    "public class S "
    "  public static method E(owned a: Array<ExceptionInfo>): int "
    "    return a.Count; "
    "  end E; "
    "end S; ";
constexpr char kSink[] =
    "public class S "
    "  public static method E(owned i: I?) end E; "
    "end S; ";
constexpr char kException[] =
    "using var c := new Exception(\"c\"); "
    "using var e := new Exception(\"e\", c); ";

// `body` is Main's statement list; `decls` go before it.
std::string program(const std::string& body, const std::string& decls = "") {
    return "module M; "
           "public class I "
           "  public constructor() end constructor; "
           "end I; " +
           decls +
           "public class Program "
           "  public static method Main(): int " +
           body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

}  // namespace

// The issue's repro and its position table, `return` below.
BEZEL_TEST(builtin_property_at_owned_sink_10901,
           exception_chain_is_refused_at_every_owned_sink_spec_28_8) {
    const std::string e = kException;
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"argument", program(e + "S.E(e.CauseChain); ", kChainSink)},
             {"argument, `?.`",
              program("var e: Exception? := new Exception(\"e\"); "
                      "S.E(e?.CauseChain); ",
                      "public class S "
                      "  public static method E("
                      "      owned a: Array<ExceptionInfo>?) end E; "
                      "end S; ")},
             {"OwningArray.Add",
              program(e + "using var a := new OwningArray<Array<ExceptionInfo>>("
                          "); a.Add(e.CauseChain); ")},
             {"bare read in a subclass",
              program("",
                      std::string(kChainSink) +
                          "public class MyEx: Exception "
                          "  public constructor(m: string) base(m); "
                          "  end constructor; "
                          "  public method F(): int "
                          "    return S.E(CauseChain); "
                          "  end F; "
                          "end MyEx; ")},
             {"`this.` read in a subclass",
              program("",
                      std::string(kChainSink) +
                          "public class MyEx: Exception "
                          "  public constructor(m: string) base(m); "
                          "  end constructor; "
                          "  public method F(): int "
                          "    return S.E(this.CauseChain); "
                          "  end F; "
                          "end MyEx; ")},
             {"type parameter with an Exception bound",
              program("",
                      std::string(kChainSink) +
                          "public class G "
                          "  public static method F<X>(x: X): int "
                          "      where X: Exception "
                          "    return S.E(x.CauseChain); "
                          "  end F; "
                          "end G; ")}},
            kBorrowPassed),
        "");
}

BEZEL_TEST(builtin_property_at_owned_sink_10901,
           stdlib_property_is_refused_in_an_owned_return_spec_28_3) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"CauseChain",
              program("",
                      "public class R "
                      "  public static method F(e: Exception): "
                      "      owned Array<ExceptionInfo> "
                      "    return e.CauseChain; "
                      "  end F; "
                      "end R; ")},
             {"LinkedList.First",
              program("",
                      "public class R "
                      "  public static method F(l: LinkedList<I>): owned I? "
                      "    return l.First; "
                      "  end F; "
                      "end R; ")}},
            kBorrowReturned),
        "");
}

// The other built-in properties whose value is a class. The two tasks are lent
// by their source (stdlib §6.7: "Stored tasks are exposed as properties ...,
// whose reads are borrows of the source's storage"); a user getter over a
// stored task lends in the same way. `Console.In` is #9329's repro.
BEZEL_TEST(builtin_property_at_owned_sink_10901,
           stdlib_class_valued_properties_are_refused_spec_28_3) {
    const std::string task =
        "public class S "
        "  public static method E(owned t: Task<int>) end E; "
        "end S; ";
    const std::string list =
        "using var i := new I(); "
        "using var l := new LinkedList<I>(); "
        "l.AddLast(i); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"TaskCompletionSource.Task",
              program("using var s := new TaskCompletionSource<int>(); "
                      "s.SetResult(1); S.E(s.Task); ",
                      task)},
             {"user getter over a stored task",
              program("using var k := new K(); S.E(k.T); ",
                      task +
                          "public class K "
                          "  public owned F: Task<int>; "
                          "  public constructor() "
                          "    this.F := Task.FromResult<int>(5); "
                          "  end constructor; "
                          "  public property T: Task<int> "
                          "    get => this.F; "
                          "  end T; "
                          "end K; ")},
             {"LinkedList.First", program(list + "S.E(l.First); ", kSink)},
             {"LinkedList.First!", program(list + "S.E(l.First!); ", kSink)},
             {"LinkedListNode.Value",
              program(list + "S.E(l.FirstNode!.Value); ", kSink)},
             {"IEnumerator.Current",
              program("using var i := new I(); "
                      "using var a := new Array<I>(); "
                      "a.Add(i); "
                      "using var e := a.GetEnumerator(); "
                      "if e.MoveNext() then S.E(e.Current); end if; ",
                      kSink)},
             {"TypeInitializationException.InnerException",
              program("using var e := new TypeInitializationException(\"m\"); "
                      "S.E(e.InnerException); ",
                      "public class S "
                      "  public static method E(owned x: Exception?) end E; "
                      "end S; ")},
             {"Console.In",
              program("using var h := new H(Console.In); ",
                      "public class H "
                      "  private owned r: TextReader; "
                      "  public constructor(r: owned TextReader) "
                      "    this.r := r; "
                      "  end constructor; "
                      "end H; ")}},
            kBorrowPassed),
        "");
}
