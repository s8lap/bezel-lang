// Issue #10902 — `move` of a getter read was refused in a local declaration and
// in a field store, and accepted as an argument, in `return` and in an owning
// collection's `Add`, where the value then had two owners.
//
// §28.8.1 (v0.366) closes the operand set of `move`: a named binding, an
// `owned` field, a collection slot. A property read is none of them: §23.5,
// "accessor read faces are lend-only; transfer-out is a method". The check ran
// only in the walk that handles initializers and stores. The argument and
// `owned`-return walks now ask the same question first
// (`MethodOwnership::rejectMoveOfPropertyRead`), and the question covers the
// properties the standard library declares (#10901's `move` rows). Still
// accepted, and not tested here: `lambda() => move k.G` and
// `(move k.G).Dispose()`.
//
// On the base every program below is accepted; under ASan each reads or frees
// the getter's value after its owner has disposed it.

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

constexpr char kMoveOfProperty[] = "`move` is not admitted on a property";

constexpr char kDecls[] =
    "public class K "
    "  public owned F: I; "
    "  public constructor() this.F := new I(); end constructor; "
    "  public property G: I get => this.F; end G; "
    "end K; "
    "public class S "
    "  public static method E(owned i: I) i.Dispose(); end E; "
    "  public static method R(k: K): owned I return move k.G; end R; "
    "end S; ";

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

std::string declsWithoutReturn() {
    std::string d = kDecls;
    const std::string r =
        "  public static method R(k: K): owned I return move k.G; end R; ";
    return d.erase(d.find(r), r.size());
}

}  // namespace

// The issue's repro and its table: the positions outside an initializer.
BEZEL_TEST(move_of_getter_read_10902,
           move_of_a_user_getter_is_refused_at_every_owned_sink_spec_28_8_1) {
    const std::string k = "using var k := new K(); ";
    BEZEL_EXPECT_EQ(
        notRefused(
            {{"argument", program(k + "S.E(move k.G); ", declsWithoutReturn())},
             {"argument, `!`",
              program(k + "S.E(move k.G!); ", declsWithoutReturn())},
             {"return", program(k + "using var i := S.R(k); ", kDecls)},
             {"OwningArray.Add",
              program(k + "using var a := new OwningArray<I>(); "
                          "a.Add(move k.G); ",
                      declsWithoutReturn())}},
            kMoveOfProperty),
        "");
}

// The same refusal for a property the standard library declares.
BEZEL_TEST(move_of_getter_read_10902,
           move_of_a_stdlib_property_is_refused_spec_28_8_1) {
    const std::string s =
        "using var s := new TaskCompletionSource<int>(); s.SetResult(1); ";
    const std::string e =
        "using var c := new Exception(\"c\"); "
        "using var e := new Exception(\"e\", c); ";
    BEZEL_EXPECT_EQ(
        notRefused({{"var, CauseChain",
                     program(e + "var c2 := move e.CauseChain; ")},
                    {"using var, CauseChain",
                     program(e + "using var c2 := move e.CauseChain; ")},
                    {"using var, Task",
                     program(s + "using var t := move s.Task; ")}},
                   kMoveOfProperty),
        "");
}
