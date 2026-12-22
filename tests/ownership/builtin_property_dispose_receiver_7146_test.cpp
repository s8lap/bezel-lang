// Issue #7146 — `Dispose()` through a property the STANDARD LIBRARY declares
// was accepted, where the same call through a user's getter was refused.
//
// §28.3's producers table (v0.366) classifies "Property access `obj.P`
// (instance getter)" and "Static property access `T.P` (class-typed result)" as
// Borrowed, and says nothing about who declares the property. §28.6 *Who may
// call `Dispose()`* refuses a call through a borrow. Sema types a built-in
// property by name and records no symbol, so the receiver rule, which looked
// for a `PropertySymbol`, never saw one; #10013 had added the two exception
// chain properties by name. `sema::readsBuiltinProperty` now answers for all of
// them from the declaration tables, and #10013's own rows stay green through
// it (exception_chain_dispose_receiver_10013_test.cpp).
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

constexpr char kGetterResult[] = "cannot call `Dispose()` on a getter result";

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

// The issue's repro, and the other built-in properties whose value is a class.
BEZEL_TEST(builtin_property_dispose_receiver_7146,
           stdlib_property_result_is_a_borrow_receiver_spec_28_6) {
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"TaskCompletionSource.Task",
              program("using var s := new TaskCompletionSource<int>(); "
                      "s.SetResult(1); "
                      "s.Task.Dispose(); ")},
             {"LinkedList.First",
              program("using var i := new I(); "
                      "using var l := new LinkedList<I>(); "
                      "l.AddLast(i); "
                      "l.First?.Dispose(); ")},
             {"LinkedListNode.Value",
              program("using var i := new I(); "
                      "using var l := new LinkedList<I>(); "
                      "l.AddLast(i); "
                      "l.FirstNode!.Value.Dispose(); ")},
             {"IEnumerator.Current",
              program("using var i := new I(); "
                      "using var a := new Array<I>(); "
                      "a.Add(i); "
                      "using var e := a.GetEnumerator(); "
                      "if e.MoveNext() then e.Current.Dispose(); end if; ")},
             {"Dictionary.Keys",
              program("using var d := new Dictionary<string, int>(); "
                      "d.Keys.Dispose(); ")},
             {"Console.In (static)", program("Console.In.Dispose(); ")},
             {"TypeInitializationException.InnerException",
              program("using var e := new TypeInitializationException(\"m\"); "
                      "e.InnerException?.Dispose(); ")}},
            kGetterResult),
        "");
}
