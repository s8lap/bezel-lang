// Regression tests for issue #9828 -- a user `GetEnumerator()` that THROWS,
// reached through a stdlib §5 terminal over an `IEnumerable<T>`-typed receiver,
// leaks.
//
// WHAT THE DOCUMENTS REQUIRE.
//   * spec §28.3 *Exception-path discharge* (v0.360): exceptions do not
//     produce leaks; §28.3.11 gives an unbound temporary the same discharge.
//   * stdlib §5 (v0.360): the §5 terminals are defined over any
//     `IEnumerable<T>`, including a user class implementing it.
//
// THE DEFECT (MEASURED on r30-c1, the issue's repro): `v.Count()` over an
// `IEnumerable<int>` local whose `GetEnumerator()` throws leaked 3200 B in 200
// allocations over 200 iterations: `materializeVtableIEnumerableToArray` made
// the slot-4 call with no pending check, then allocated the snapshot and went
// on to drive a non-existent enumerator.
//
// The throwing call is the compiler's own eager `GetEnumerator()` while it
// builds the §29.11 wrapper that views a user class as an `IEnumerable<T>`
// (`wrapUserClassAsIEnumerable`); the unbound temporary source was on no
// unwind list. THE FIX registers it for the unwind edge across that call. The
// slot-4 call inside `materializeVtableIEnumerableToArray` (a later
// `GetEnumerator()` that throws) also gets a pending check before the
// snapshot is allocated; it gives back a temporary source only.
//
// Every program loops 200 times; rows go through `runAotChecked`.

#include "support/aot_support.hpp"
#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "test_harness.hpp"

#include <string>
#include <vector>

using bezel::test::runAotChecked;

namespace {

// `throwOn`: the `_calls` value at which `GetEnumerator` throws. Per §29.2
// (v0.366) each enumeration calls it once, and the binding does not call it.
// (The binding did until #10009.)
std::string source(const std::string& cls, int throwOn) {
    return "module Conf;\n"
           "public class TEnum: IEnumerator<int>\n"
           "  private _i: int := 0;\n"
           "  public constructor() end constructor;\n"
           "  public method MoveNext(): bool\n"
           "    _i := _i + 1;\n"
           "    return _i <= 4;\n"
           "  end MoveNext;\n"
           "  public property Current: int => _i;\n"
           "end TEnum;\n"
           "public class " + cls + ": IEnumerable<int>\n"
           "  private _calls: int := 0;\n"
           "  public constructor() end constructor;\n"
           "  public method GetEnumerator(): owned IEnumerator<int>\n"
           "    _calls := _calls + 1;\n"
           "    if _calls = " + std::to_string(throwOn) +
           " then throw new InvalidOperationException(\"boom\"); end;\n"
           "    return new TEnum();\n"
           "  end GetEnumerator;\n"
           "end " + cls + ";\n";
}

// Each use runs in its OWN try, with its own binding of `v`.
std::string prog(const std::string& src, const std::string& decl,
                 const std::vector<std::string>& uses,
                 const std::string& extra = "",
                 const std::string& init = "new TSource()") {
    std::string body;
    for (const auto& u : uses)
        body += "      try\n        var v: " + decl + " := " + init + ";\n"
                "        " + u + "\n      catch\n"
                "        var e: InvalidOperationException => caught := caught + 1;\n"
                "      end;\n";
    return src + "public class Program\n" + extra +
           "  public static method Main()\n"
           "    var caught := 0;\n"
           "    var total := 0;\n"
           "    for var i in 0..<200 do\n" + body +
           "    end for;\n"
           "    Console.WriteLine(caught);\n"
           "    Console.WriteLine(total);\n"
           "  end Main;\n"
           "end Program;\n";
}

void expectClean(const std::string& program, const std::string& out) {
    auto r = runAotChecked(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

const std::vector<std::string> kAllTerminals = {
    "total := total + v.Count();",
    "total := total + v.Sum();",
    "total := total + v.Min();",
    "total := total + v.Max();",
    "if v.Any() then total := total + 1; end;",
    "if v.All(lambda(x) => x > 0) then total := total + 1; end;",
    "total := total + v.First();",
    "total := total + v.ToArray().Count;",
    "if v.Contains(3) then total := total + 1; end;",
    "total := total + v.Aggregate(0, lambda(a, x) => a + x);",
};

}  // namespace

// The issue's own program (modulo the unused enumerator that always threw).
BEZEL_TEST(materialize_getenumerator_throw_9828, count_over_interface_local) {
    expectClean(prog(source("TSource", 1), "IEnumerable<int>",
                     {"total := total + v.Count();"}),
                "200\n0\n");
}

BEZEL_TEST(materialize_getenumerator_throw_9828, every_terminal_over_interface_local) {
    expectClean(prog(source("TSource", 1), "IEnumerable<int>", kAllTerminals),
                "2000\n0\n");
}

// The throw is the terminal's own slot-4 call, after an enumeration that
// succeeded: the named source belongs to `v`'s scope and must not be freed
// twice, and no snapshot / enumerator exists to give back.
BEZEL_TEST(materialize_getenumerator_throw_9828, terminal_slot4_call_throws_named_source) {
    std::vector<std::string> uses;
    for (const std::string& terminal : kAllTerminals)
        uses.push_back("total := total + v.Count() - 4; " + terminal);
    expectClean(prog(source("TSource", 2), "IEnumerable<int>", uses),
                "2000\n0\n");
}

// A generic user source `Gen<int>`.
BEZEL_TEST(materialize_getenumerator_throw_9828, generic_user_source) {
    std::string src =
        "module Conf;\n"
        "public class GEn<T>: IEnumerator<T>\n"
        "  private _i: int := 0;\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method MoveNext(): bool\n"
        "    _i := _i + 1;\n"
        "    return _i <= 4;\n"
        "  end MoveNext;\n"
        "  public property Current: T => _v;\n"
        "end GEn;\n"
        "public class Gen<T>: IEnumerable<T>\n"
        "  private _v: T;\n"
        "  public constructor(v: T) _v := v; end constructor;\n"
        "  public method GetEnumerator(): owned IEnumerator<T>\n"
        "    throw new InvalidOperationException(\"boom\");\n"
        "  end GetEnumerator;\n"
        "end Gen;\n";
    expectClean(prog(src, "IEnumerable<int>",
                     {"total := total + v.Count();"}, "", "new Gen<int>(5)"),
                "200\n0\n");
}

// A temporary source reaching the terminal: `new TSource().Count()` is a
// concrete-class receiver, `Make()` an `owned IEnumerable<int>` producer.
BEZEL_TEST(materialize_getenumerator_throw_9828, temporary_sources) {
    expectClean(
        source("TSource", 1) +
        "public class Program\n"
        "  public static method Make(): owned IEnumerable<int>\n"
        "    return new TSource();\n"
        "  end Make;\n"
        "  public static method Main()\n"
        "    var caught := 0;\n"
        "    var total := 0;\n"
        "    for var i in 0..<200 do\n"
        "      try total := total + new TSource().Count();\n"
        "      catch var e: InvalidOperationException => caught := caught + 1; end;\n"
        "      try total := total + Make().Sum();\n"
        "      catch var e2: InvalidOperationException => caught := caught + 1; end;\n"
        "    end for;\n"
        "    Console.WriteLine(caught);\n"
        "    Console.WriteLine(total);\n"
        "  end Main;\n"
        "end Program;\n",
        "400\n0\n");
}

// The concrete-class local (no interface view).
BEZEL_TEST(materialize_getenumerator_throw_9828, concrete_class_local) {
    expectClean(prog(source("TSource", 1), "TSource", kAllTerminals),
                "2000\n0\n");
}

// CONTROL (never-worse): a GetEnumerator that never throws is unchanged.
BEZEL_TEST(materialize_getenumerator_throw_9828, control_non_throwing_source) {
    expectClean(prog(source("TSource", 99), "IEnumerable<int>",
                     {"total := total + v.Count() + v.Sum();"}),
                "0\n2800\n");
}
