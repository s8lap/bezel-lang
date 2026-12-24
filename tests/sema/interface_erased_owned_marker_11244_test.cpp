// #11244 (§11.2 "owned in interface signatures" / §28.1 clause 3 / §36.2,
// v0.376): at a value or runtime-managed implementing type, the `owned` marker
// of an interface member's slot whose declared type is a BARE TYPE PARAMETER
// of the interface is ERASED by the substitution, so the implementation is
// spelled WITHOUT the marker.
//
// THE RULE. §11.2: "for a slot whose declared type is a bare type parameter of
// the interface, the marker is read from the substituted signature, so at a
// value or runtime-managed implementing type a declared `owned` marker is
// erased by the substitution (§36.2) and the implementation is spelled without
// the marker (which the concrete type would reject)". §36.2 clause 3: "every
// rule keyed on the marker — §11.2/§12.1 signature matching, §22.3's call-site
// marker — reads the erased substituted form".
//
// THE DEFECT. The INSTANCE arm of §11.2's signature comparison read the
// interface member's marker as DECLARED — `ip->modifier` — and compared it with
// the implementation's marker as declared. So `class G: I<string>`
// implementing `method Id(owned x: T): owned T` was refused with two
// diagnostics: "method `Id` does not match interface member `Id`'s parameter
// modifier" and "…'s `owned` return modifier". The STATIC arm
// (`checkStaticInterfaceConformance`) has applied the erasure since §28.1
// v0.196 (#2063); this fix makes the INSTANCE arm read the SAME predicate
// (`ownedMarkerErasedAtSubstitutedType`) on the SAME substituted type.
//
// THE ERASURE IS KEYED ON THE SUBSTITUTED TYPE. At a CLASS or INTERFACE type
// argument the marker still counts — the implementation must repeat it — and a
// concretely spelled `owned C` interface parameter (already validated at the
// interface's own declaration) is unaffected. Those two shapes are the
// "must-still-refuse" neighbours; they keep the SAME verdict on both arms (the
// program is REFUSED on both), so they travel as conformance-corpus
// candidates in this lane's probe directory (`corpus-candidates/`), not as
// gtest rows.
//
// THE ROWS. Every row below is RED on the base (the program is REFUSED there)
// and GREEN with the fix.
//
// THE ORACLE. `runAot` / `runAotChecked` — the strict AOT path (fork-isolated
// compile + link + exec). The rows assert the EXACT stdout, and the leak row
// runs under ASan/LSan over 200 turns, so a dispatch that also leaked could not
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

// The issue's own repro, verbatim: the interface's `owned x: T` and `owned T`
// are erased at the `string` substitution, so the implementation spells both
// slots without the marker. The expected total is 1380: every one of the 200
// turns reads back the length of the string it passed in
// ("a" + k.ToString() has 1 + len(k) characters, and the turn counts it twice).
BEZEL_TEST(interface_erased_owned_marker_11244,
           issue_repro_the_marker_is_erased_at_a_string_substitution_spec_11_2) {
    auto r = runAot(R"(
module M;
import System;
import System.Collections.Generic;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public interface I<T>
  method Id(owned x: T): owned T;
end I;
public class G: I<string>
  public method Id(x: string): string => x;
end G;
public class P
  static method Work(k: int): int
    var g0 := new G();
    var g: I<string> := g0;
    var r := g.Id("a" + k.ToString());
    return r.Length + g.Id("a" + k.ToString()).Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + P.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end P;
)");
    ranWith(r, "1380\n");
}

// The VALUE-TYPE row: `int` is a value type, so the marker erases there too
// and the implementation's slots are spelled `int` (the concrete type would
// reject `owned` on an `int`).
BEZEL_TEST(interface_erased_owned_marker_11244,
           at_an_int_substitution_the_marker_erases_spec_11_2) {
    auto r = runAot(R"(
module M;
public interface I<T>
  method Id(owned x: T): owned T;
end I;
public class G: I<int>
  public method Id(x: int): int => x;
end G;
public class Program
  public static method Main(): int
    var g: I<int> := new G();
    Console.WriteLine(g.Id(7));
    return 0;
  end Main;
end Program;
)");
    ranWith(r, "7\n");
}

// The RECORD row: a record is a value type (§9.1), so the marker erases at a
// record substitution as well, and the implementation's slots are spelled with
// the record type.
BEZEL_TEST(interface_erased_owned_marker_11244,
           at_a_record_substitution_the_marker_erases_spec_11_2) {
    auto r = runAot(R"(
module M;
public record Pair(X: int, Y: int);
public interface I<T>
  method Id(owned x: T): owned T;
end I;
public class G: I<Pair>
  public method Id(x: Pair): Pair => x;
end G;
public class Program
  public static method Main(): int
    var g: I<Pair> := new G();
    var r := g.Id(new Pair(11, 22));
    Console.WriteLine(r.X);
    return 0;
  end Main;
end Program;
)");
    ranWith(r, "11\n");
}

// BOUNDARY CONTROL 1 — the ASan/LSan leg over the issue's 200 turns (§37: the
// ownership net). The erased marker means the implementation's parameter is a
// BORROW, so the caller's string crosses the interface call as a borrow and
// the returned string is the implementation's own borrow of it: a leak, a
// double free or an over-release in that path would have to hide under 200
// iterations to escape this row. Red on the base (the program is refused
// there), and red under a plausible wrong fix — one that keeps the marker on
// the implementation's parameter (an ownership transfer the caller never
// agreed to) or releases the returned borrow.
BEZEL_TEST(interface_erased_owned_marker_11244,
           the_erased_marker_path_over_200_turns_is_leak_free_spec_11_2_28_9) {
    auto r = runAotChecked(R"(
module M;
public interface I<T>
  method Id(owned x: T): owned T;
end I;
public class G: I<string>
  public method Id(x: string): string => x;
end G;
public class P
  static method Work(k: int): int
    var g0 := new G();
    var g: I<string> := g0;
    var r := g.Id("a" + k.ToString());
    return r.Length + g.Id("a" + k.ToString()).Length;
  end Work;
  public static method Main(): int
    var tot := 0;
    for var k in 0..<200 do tot := tot + P.Work(k); end for;
    Console.WriteLine(tot);
    return 0;
  end Main;
end P;
)");
    ranWith(r, "1380\n");
    assertNoLeak(r);
}

// BOUNDARY CONTROL 2 — the TWO-MODULE leg (§2.8.2 / §2.8.3 rule 4: "an
// external instantiation behaves identically to a same-module instantiation
// of the same generic at the same arguments"). The interface is IMPORTED and
// the implementation is local; the interface's `owned x: T` is erased at the
// importer's `string` substitution, so the local implementation spells its
// slots without the marker. Red on the base (the importer is refused there).
BEZEL_TEST(interface_erased_owned_marker_11244,
           two_modules_the_imported_interface_marker_is_erased_spec_11_2) {
    const std::string lib =
        "module Lib11244;\n"
        "public interface I<T>\n"
        "  method Id(owned x: T): owned T;\n"
        "end I;\n";
    const std::string app =
        "module App11244;\n"
        "import Lib11244;\n"
        "public class G: Lib11244.I<string>\n"
        "  public method Id(x: string): string => x;\n"
        "end G;\n"
        "public class Program11244\n"
        "  public static method Main(): int\n"
        "    var g: Lib11244.I<string> := new G();\n"
        "    var r := g.Id(\"a\");\n"
        "    Console.WriteLine(r.Length);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program11244;\n";
    auto r = runAotModules({ModuleSource{"Lib11244", lib},
                             ModuleSource{"App11244", app}},
                            "App11244");
    ranWith(r, "1\n");
}

// `Object` is the root CLASS (§8.1), so §36.2 keeps the marker there: an
// implementation that repeats it is valid, and one that drops it would keep a
// borrow of a value the caller hands over.
BEZEL_TEST(interface_erased_owned_marker_11244,
           at_the_root_class_the_marker_stays_spec_36_2) {
    const auto program = [](const std::string& slots) {
        return "module M; "
               "public class Dog "
               "  public N: int; "
               "  public constructor(n: int) N := n; end constructor; "
               "end Dog; "
               "public interface I<T> "
               "  method Mk(): owned T; "
               "  method Put(owned x: T); "
               "end I; "
               "public class G: I<Object> "
               "  public constructor() end constructor; " + slots +
               "end G; "
               "public class Program "
               "  public static method Main(): int "
               "    using var g := new G(); "
               "    var i: I<Object> := g; "
               "    var n := 0; "
               "    for var k in 0..<200 do "
               "      using var o := i.Mk(); "
               "      if o is Dog then n := n + 1; end if; "
               "      i.Put(new Dog(k)); "
               "    end for; "
               "    Console.WriteLine(n); "
               "    return 0; "
               "  end Main; "
               "end Program;";
    };
    auto kept = runAotChecked(
        program("  public method Mk(): owned Object => new Dog(4); "
                "  public method Put(owned x: Object) end Put; "));
    ranWith(kept, "200\n");
    assertNoLeak(kept);
    const auto dropped = runAot(
        program("  public method Mk(): owned Object => new Dog(4); "
                "  public method Put(x: Object) end Put; "));
    BEZEL_EXPECT_TRUE(
        diagnosticText(dropped).find("method `Put` does not match interface "
                                     "member `Put`'s parameter modifier") !=
        std::string::npos);
}
