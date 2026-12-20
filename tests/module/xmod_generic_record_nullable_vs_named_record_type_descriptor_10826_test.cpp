// Regression test for #10826 — the per-instantiation runtime type DESCRIPTOR
// (`td$`) spelled a NULLABLE type argument by appending `n` to the mangled
// name, so a nullable `Q?` and a record NAMED `Qn` spelled the SAME
// `<module>.Qn`. `Gen<Q?>` and `Gen<Qn>` therefore minted ONE `td$` global in
// two modules, the LinkOnceODR link merged the two descriptors into ONE
// runtime type identity, and `is Gen<Q?>` on a `Gen<Qn>` value answered TRUE.
//
// THE DEFECT (measured on r30-c1, the issue's literal repro — three REAL
// modules, MA the exporter, MB the second exporter, App the asker):
//   nm libMA.o -> V td$MA.Gen.1_MA.Qn      (MA's `Gen<Qn>`)
//   nm libMB.o -> V td$MA.Gen.1_MA.Qn      (MB's `Gen<Q?>` — the SAME name)
//   the linked program holds ONE weak `td$MA.Gen.1_MA.Qn`, and
//   `MA2.Make() is Gen<Q?>` (a `Gen<Qn>` value) prints `True`.
//
// (The collision needs the two colliding mints in TWO modules: inside ONE
// module LLVM renames the second global, so a single-module program answers
// correctly by accident.)
//
// THE DOCUMENTS REQUIRE.
//   * spec §12.7 (v0.363): "`is T` tests whether a value is an instance of `T`"
//     — decided by the value's OWN runtime type.
//   * spec §2.8.3 rule 3 (v0.363): a type's identity is its declaring module,
//     qualified name and generic arity; `Q?` and `Qn` are TWO types.
//   * spec §2.8.3 rule 4 (v0.363): one runtime type identity per type, so an
//     `is` test matches identically regardless of which artifact produced the
//     value or performs the test.
//
// THE FIX: the descriptor's global name is spelled with `typeIdentitySpelling`
// — the INJECTIVE spelling #10833 gave the itab key and the per-instantiation
// box vtable (`Q?` and `Qn` are two spellings; a prelude type is spelled
// module-independently).
//
// THE ORACLE: `runAotModules` / `runAotModulesChecked` — the REAL AOT path
// over REAL modules (a cross-module program has no single-module spelling).
//
// EVERY ROW IS RED ON THE BASE: the `is Gen<Q?>` answer is `True` there.
//
// per §12.7, §2.8.3 rules 3 and 4, v0.363, #10826, #10833

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;

namespace {

// The exporter: a nullable-able record `Q`, a DIFFERENT record named `Qn`
// (the nullable's OLD mangle), a generic record `Gen<T>`, and the factory
// that makes a `Gen<Qn>`.
const char kLibA[] =
    "module MA; import System; "
    "public record Q(V: int); "
    "public record Qn(V: long, S: string, W: long, Z: long); "
    "public record Gen<T>(V: T); "
    "public class MA2 "
    "  public static method Make(): Object "
    "    return new Gen<Qn>(new Qn(7L, \"s\", 2L, 3L)); end Make; "
    "end MA2; ";

// The second exporter: it makes a `Gen<Q?>` — the instantiation whose
// descriptor collides with MA's `Gen<Qn>` descriptor.
const char kLibB[] =
    "module MB; import System; import MA; "
    "public class N "
    "  public static method NewGen(): Object "
    "    var q: Q? := new Q(1); "
    "    return new Gen<Q?>(q); end NewGen; "
    "end N; ";

// The leak leg's library: the SAME shape with a CLASS `Gen<T>`. A §8.6 BOX
// returned across a module boundary is NOT released (the pre-existing
// #10194 return-position family — MEASURED on the base as well), so the
// record shape cannot carry a "no leak" assertion. A class instance IS
// released at the `using` scope end, so the class shape carries the leak leg
// over the SAME descriptor path.
const char kLibAClass[] =
    "module MA; import System; "
    "public record Q(V: int); "
    "public record Qn(V: long, S: string, W: long, Z: long); "
    "public class Gen<T> "
    "  public V: T; "
    "  public constructor(v: T) V := v; end constructor; "
    "end Gen; "
    "public class MA2 "
    "  public static method Make(): Object "
    "    return new Gen<Qn>(new Qn(7L, \"s\", 2L, 3L)); end Make; "
    "end MA2; ";

const char kLibBClass[] =
    "module MB; import System; import MA; "
    "public class N "
    "  public static method NewGen(): Object "
    "    var q: Q? := new Q(1); "
    "    return new Gen<Q?>(q); end NewGen; "
    "end N; ";

std::string appSource(const std::string& body) {
    return "module App; import System; import MA; import MB; "
           "public class Program "
           "  public static method Main(): int " + body +
           "    return 0; "
           "  end Main; "
           "end Program;";
}

JitResult runApp(const std::string& libA, const std::string& libB,
                 const std::string& body) {
    return bezel::test::runAotModules(
        {ModuleSource{"MA", libA}, ModuleSource{"MB", libB},
         ModuleSource{"App", appSource(body)}},
        "App");
}

JitResult runAppChecked(const std::string& libA, const std::string& libB,
                         const std::string& body) {
    return bezel::test::runAotModulesChecked(
        {ModuleSource{"MA", libA}, ModuleSource{"MB", libB},
         ModuleSource{"App", appSource(body)}},
        "App");
}

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes.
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

// The program compiled, linked and ran to completion with the exact output,
// and neither AddressSanitizer nor the §28.9 over-release check fired.
void ranWith(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") == std::string::npos);
}

}  // namespace

// §12.7 / §2.8.3 rule 3: `Gen<Q?>` and `Gen<Qn>` are two types, so a
// `Gen<Qn>` value is NOT a `Gen<Q?>` and a `Gen<Q?>` value is NOT a `Gen<Qn>`.
//
//   v is Gen<Q?> -> False   (MA's Gen<Qn> value, asked in the App)
//   v is Gen<Qn> -> True    (MA's Gen<Qn> value, asked in the App)
//   w is Gen<Q?> -> True    (MB's Gen<Q?> value, asked in the App)
//   w is Gen<Qn> -> False   (MB's Gen<Q?> value, asked in the App)
//
// On the base the FIRST answer is True (the two `td$` globals merged in the
// link) and the second is False (the App's `Gen<Qn>` descriptor landed on the
// renamed symbol).
BEZEL_TEST(xmod_generic_record_nullable_vs_named_record_type_descriptor_10826,
           imported_value_tested_against_the_nullable_type_argument) {
    JitResult r = runApp(
        kLibA, kLibB,
        "var v: Object := MA2.Make(); "
        "Console.WriteLine(v is Gen<Q?>); "
        "Console.WriteLine(v is Gen<Qn>); "
        "var w: Object := N.NewGen(); "
        "Console.WriteLine(w is Gen<Q?>); "
        "Console.WriteLine(w is Gen<Qn>); ");
    ranWith(r, "False\nTrue\nTrue\nFalse\n");
}

// The same crossing 200 times under the checked oracle (ASan/LSan): the
// answers are the same every iteration and nothing leaks. On the base the
// count is 20200 (the `is Gen<Q?>` test wrongly matched every `Gen<Qn>`
// value, and the `is Gen<Qn>` test wrongly missed every one).
BEZEL_TEST(xmod_generic_record_nullable_vs_named_record_type_descriptor_10826,
           issue_repro_200x_no_leak) {
    JitResult r = runAppChecked(
        kLibAClass, kLibBClass,
        "var n := 0; "
        "for var i in 0..<200 do "
        "  using var v: Object := MA2.Make(); "
        "  using var w: Object := N.NewGen(); "
        "  if (v is Gen<Q?>) then n := n + 1; end if; "
        "  if (v is Gen<Qn>) then n := n + 10; end if; "
        "  if (w is Gen<Q?>) then n := n + 100; end if; "
        "  if (w is Gen<Qn>) then n := n + 1000; end if; "
        "end for; "
        "Console.WriteLine(n); ");
    ranWith(r, "22000\n");
    assertNoLeak(r);
}
