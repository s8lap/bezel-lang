// #11245 (§12.1, v0.376): an override may declare a parameter as `T?` where the
// overridden member declares `T` — "the same contravariant nullability widening
// §11.2 grants interface implementations, admitted here for the same recorded
// reason (the override accepts more inputs than the virtual slot promises to
// pass; the reasoning applies verbatim), and limited as §11.2 limits it, to a
// by-value parameter".
//
// THE DEFECT. The widening was refused whenever the base member's parameter type
// was a BARE TYPE PARAMETER — `class Mid<T>: VB<T>` with
// `public override method M(x: T?): string` over `public virtual method M(x: T):
// string` — with "override of `M` does not match the base member's parameter
// types (§12.1)". The §11.2 INTERFACE twin of the very same shape was (and is)
// admitted: `class G<T>: IV<T>` with `public method M(x: T?): string`
// implementing `method M(x: T): string;` compiles and runs.
//
// §12.1's sentence admits the widening for `T` generally, so the override side
// must admit it where the interface side does. The base member's `T` is the
// class's OWN type parameter, and §14.1 settles it PER INSTANTIATION: at
// `T = int` the `int` -> `int?` representation change is decided where the
// substituted value's representation is known, so the call through the base
// reads the caller's value.
//
// THE ROWS. Every row below is RED on the base (the program is REFUSED there)
// and GREEN with the fix. The "must stay refused" neighbours (the reverse
// narrowing, a `ref`/`out` parameter, a different type parameter, a different
// concrete type, a widened RETURN type, and narrowing back down an override
// chain) are NOT gtest rows — they keep the SAME verdict on both arms (the
// program is REFUSED on both), so they travel as conformance-corpus candidates
// in this lane's probe directory (`corpus-candidates/` under the lane's
// scratch tree).
//
// THE ORACLE. `runAot` / `runAotChecked` — the strict AOT path (fork-isolated
// compile + link + exec). The rows assert the EXACT stdout, and the leak rows
// run under ASan/LSan over 200 turns, so a dispatch that also leaked could not
// hide.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::runAotModules;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes (LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0).
void assertNoLeak(const JitResult& r) {
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary = bezel::test::aot_detail::parseLeakSummary(
        text, leakedBytes, leakedAllocs);
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(sawSummary ? leakedAllocs : 0ull, 0ull);
    BEZEL_EXPECT_EQ(sawSummary ? leakedBytes : 0ull, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

}  // namespace

// The issue's own repro: the class's OWN type parameter is widened, and the
// call runs through the BASE's static type (§12.1: "the override runs").
BEZEL_TEST(override_type_parameter_widening_11245,
           issue_repro_widens_the_class_type_parameter_spec_12_1) {
    auto r = runAot(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class Mid<T>: VB<T>
  public constructor() end constructor;
  public override method M(x: T?): string
    if x = null then return "null"; end if;
    return "mid";
  end M;
end Mid;
public class Program
  public static method Main(): int
    var g: VB<string> := new Mid<string>();
    Console.WriteLine(g.M("a"));
    return 0;
  end Main;
end Program;
)");
    ranWith(r, "mid\n");
}

// The VALUE-TYPE row (§7.2 / §14.1): at `T = int` the `int?` representation
// differs from `int`'s, so the call through the base must still read the
// CALLER'S value — the row reads it (`x!.ToString()`), so a mis-ABI read
// cannot pass as a constant.
BEZEL_TEST(override_type_parameter_widening_11245,
           at_a_value_type_the_call_through_the_base_reads_the_value_spec_12_1) {
    auto r = runAot(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class Mid<T>: VB<T>
  public constructor() end constructor;
  public override method M(x: T?): string
    if x = null then return "null"; end if;
    return x!.ToString();
  end M;
end Mid;
public class Program
  public static method Main(): int
    var g: VB<int> := new Mid<int>();
    Console.WriteLine(g.M(7));
    return 0;
  end Main;
end Program;
)");
    ranWith(r, "7\n");
}

// The RECORD row: a record is a value type too (§9.1 / §14.2), and the row
// reads a FIELD of the caller's record through the base.
BEZEL_TEST(override_type_parameter_widening_11245,
           at_a_record_the_call_through_the_base_reads_the_value_spec_12_1) {
    auto r = runAot(R"(
module M;
public interface IX
  readonly property X: int;
end IX;
public record Pair(X: int, Y: int): IX;
public class VB<T> where T: IX
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class Mid<T>: VB<T> where T: IX
  public constructor() end constructor;
  public override method M(x: T?): string
    if x = null then return "null"; end if;
    return x!.X.ToString();
  end M;
end Mid;
public class Program
  public static method Main(): int
    var g: VB<Pair> := new Mid<Pair>();
    Console.WriteLine(g.M(new Pair(11, 22)));
    return 0;
  end Main;
end Program;
)");
    ranWith(r, "11\n");
}

// The DISPATCH row (§12.1: a call on a base-typed receiver runs the
// MOST-DERIVED override): two leaves of one family, each with its own body,
// reached through the base's static type.
BEZEL_TEST(override_type_parameter_widening_11245,
           two_leaves_dispatch_to_the_most_derived_override_spec_12_1) {
    auto r = runAot(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class VA<T>: VB<T>
  public constructor() end constructor;
  public override method M(x: T?): string
    if x = null then return "Anull"; end if;
    return "A" + x!.ToString();
  end M;
end VA;
public class VC<T>: VB<T>
  public constructor() end constructor;
  public override method M(x: T?): string
    if x = null then return "Cnull"; end if;
    return "C" + x!.ToString();
  end M;
end VC;
public class Program
  public static method Main(): int
    var a: VB<int> := new VA<int>();
    var c: VB<int> := new VC<int>();
    Console.WriteLine(a.M(1));
    Console.WriteLine(c.M(11));
    return 0;
  end Main;
end Program;
)");
    ranWith(r, "A1\nC11\n");
}

// BOUNDARY CONTROL 1 — the ASan/LSan leg over 200 turns (§37: the ownership
// net). A leak, a double free or a use-after-free in the widened dispatch
// would have to hide under 200 iterations to escape this row. Red on the base
// (the program is refused there), and red under a plausible wrong fix — one
// that boxes the argument twice, or keeps the widened slot's ownership.
BEZEL_TEST(override_type_parameter_widening_11245,
           widened_dispatch_over_200_turns_is_leak_free_spec_12_1) {
    auto r = runAotChecked(R"(
module M;
public class VB<T>
  public constructor() end constructor;
  public virtual method M(x: T): string => "base";
end VB;
public class Mid<T>: VB<T>
  public constructor() end constructor;
  public override method M(x: T?): string
    if x = null then return "null"; end if;
    return x!.ToString();
  end M;
end Mid;
public class Program
  public static method Main(): int
    var g: VB<int> := new Mid<int>();
    var tot := 0;
    for var k in 0..<200 do
      tot := tot + g.M(k + 1).Length;
    end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end Program;
)");
    ranWith(r, "492\n");
    assertNoLeak(r);
}

// BOUNDARY CONTROL 2 — the TWO-MODULE leg (§2.8.2 / §2.8.3 rule 4: "an
// external instantiation behaves identically to a same-module instantiation").
// The library declares the generic base; the importer declares the derived
// class with the widened override and calls it through the base's static
// type. Red on the base (the importer is refused there).
BEZEL_TEST(override_type_parameter_widening_11245,
           two_modules_the_widened_override_runs_through_the_imported_base_spec_12_1) {
    const std::string lib =
        "module Lib11245;\n"
        "public class VB<T>\n"
        "  public constructor() end constructor;\n"
        "  public virtual method M(x: T): string => \"base\";\n"
        "end VB;\n";
    const std::string app =
        "module App11245;\n"
        "import Lib11245;\n"
        "public class Mid<T>: Lib11245.VB<T>\n"
        "  public constructor() end constructor;\n"
        "  public override method M(x: T?): string\n"
        "    if x = null then return \"null\"; end if;\n"
        "    return \"mid\";\n"
        "  end M;\n"
        "end Mid;\n"
        "public class Program11245\n"
        "  public static method Main(): int\n"
        "    var g: Lib11245.VB<int> := new Mid<int>();\n"
        "    Console.WriteLine(g.M(7));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program11245;\n";
    auto r = runAotModules({ModuleSource{"Lib11245", lib},
                             ModuleSource{"App11245", app}},
                            "App11245");
    ranWith(r, "mid\n");
}
