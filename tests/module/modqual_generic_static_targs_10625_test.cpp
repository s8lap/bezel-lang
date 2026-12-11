// fix #10625 (§2.7 rule 2, §14.1 / §14.2, v0.361): a MODULE-QUALIFIED
// generic static call with EXPLICIT type arguments (`ModX.Box<int>.Make(7)`,
// `Lib.Box<int>.Make(7)`) must carry those type arguments into the
// instantiation — exactly as the BARE spelling (`Box<int>.Make(7)`) does.
//
// THE DEFECT, MEASURED on the base (`r30-c1`), in TWO halves:
//
//   * THE EXPRESSION SIDE. The three module-prefix arms of
//     `ExprTC::resolveMemberAccess` (the import-alias arm, the single-segment
//     module-name arm, and the partial-module-path arm) built the receiver's
//     TypeRef with `declaration = ts` and NO `genericArgs`: the reference's
//     type arguments were DROPPED. `substituteMemberType` reads the
//     receiver's `genericArgs` to build the class substitution, so with none
//     it substituted nothing and `b.Value` typed as `?` (§14.1: a member's
//     type is its declared type with the receiver's arguments substituted).
//     The program was REFUSED with "operator `+` is not defined for type `?`".
//
//   * THE CODEGEN SIDE. `Emitter::lowerCallDispatch`'s static-method arm read
//     the receiver's type arguments only from the BARE spelling's
//     IdentifierExpr, so a qualified call ran its body with NO class
//     substitution: the `new Box<T>(v)` inside it was lowered against the
//     T→i32 placeholder layout and minted the UNSPECIALIZED object (the
//     shared descriptor, not the instantiation's), so `o is Box<int>` was
//     FALSE for the value the qualified call produced.
//
// §2.7 rule 2: the qualified spelling and the bare one name the SAME entity,
// so they cannot differ in what the entity is instantiated WITH (§14.1), nor
// in what a runtime type test against it answers (§12.7).
//
// §14.2 rides along: the qualified spelling must refuse a constraint-violating
// instantiation with the SAME diagnostic the bare spelling refuses it with
// (one rule, one message) — pre-fix the qualified spelling did not even reach
// that check (it failed later, in codegen, with an IR-verification error).
//
// Oracle: runAot (single module) / runAotModules (two modules). The rows
// assert the program's exact stdout, its exit code, that it really ran (a
// toolchain SKIP fails the row instead of passing it silently), and that
// neither AddressSanitizer nor LeakSanitizer fired.
//
// ⚠ THE BARE-SPELLING CONTROLS ARE NOT ROWS HERE. `Box<int>.Make(7)` (the
// bare spelling) and the qualified spelling with NO type arguments are
// BASE-GREEN — a row that is green on the base pins nothing — so they are
// kept in the lane's scratch under `corpus-candidates/`, with the spec
// sentence each one decides.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::runAot;
using bezel::test::runAotModules;

namespace bezel::module {

namespace {

// The issue's literal repro, in its own module: the CURRENT module's own name
// qualifies a generic type whose static member is called with EXPLICIT type
// arguments. The 200-iteration loop is the neighbouring rows' shape (a leak
// repro that runs once can hide under the sanitizer's noise), and the leak
// census is the one check a conformance-corpus case cannot express.
//
// `nIs` counts the §12.7 runtime type tests that answer TRUE and `nVal` the
// reads of `b.Value` that answer 8 — the two halves of the issue's symptom.
const char* kOwnModule = R"(
module ModX;
public class Box<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
  public static method Make(v: T): owned Box<T> => new Box<T>(v);
end Box;
public class Program
  public static method Main(): int
    var nIs := 0;
    var nVal := 0;
    for var i in 0..<200 do
      var b := ModX.Box<int>.Make(7);
      var o: Object := b;
      if o is ModX.Box<int> then nIs := nIs + 1; end if;
      var v: int := b.Value + 1;
      if v = 8 then nVal := nVal + 1; end if;
    end for;
    Console.WriteLine(nIs.ToString());
    Console.WriteLine(nVal.ToString());
    return nIs + nVal - 400;
  end Main;
end Program;
)";

// The issue's literal repro, across the MODULE boundary: an IMPORTED module's
// name qualifies a generic type whose static member is called with EXPLICIT
// type arguments. The imported half is the shape §2.7 rule 2 names first ("an
// imported module's full name"), so it is the row that pins the imported
// spelling.
const char* kImportedLib = R"(
module Lib;
public class Box<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
  public static method Make(v: T): owned Box<T> => new Box<T>(v);
end Box;
)";

const char* kImportedApp = R"(
module App;
import Lib;
public class Program
  public static method Main(): int
    var nIs := 0;
    var nVal := 0;
    for var i in 0..<200 do
      var b := Lib.Box<int>.Make(7);
      var o: Object := b;
      if o is Lib.Box<int> then nIs := nIs + 1; end if;
      var v: int := b.Value + 1;
      if v = 8 then nVal := nVal + 1; end if;
    end for;
    Console.WriteLine(nIs.ToString());
    Console.WriteLine(nVal.ToString());
    return nIs + nVal - 400;
  end Main;
end Program;
)";

// §2.7 rule 2's OTHER two spellings of the same reference: a DOTTED module
// name (the rule matches "the LONGEST dotted prefix of the chain") and an
// IMPORT ALIAS (§2.2: "The alias is an additional *qualifier*, not a rename").
// All three module-prefix arms of `ExprTC::resolveMemberAccess` dropped the
// type arguments, so all three spellings need a row.
const char* kDottedLib = R"(
module A.B;
public class Box<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
  public static method Make(v: T): owned Box<T> => new Box<T>(v);
end Box;
)";

const char* kDottedApp = R"(
module App;
import A.B;
public class Program
  public static method Main(): int
    var nIs := 0;
    var nVal := 0;
    for var i in 0..<200 do
      var b := A.B.Box<int>.Make(7);
      var o: Object := b;
      if o is A.B.Box<int> then nIs := nIs + 1; end if;
      var v: int := b.Value + 1;
      if v = 8 then nVal := nVal + 1; end if;
    end for;
    Console.WriteLine(nIs.ToString());
    Console.WriteLine(nVal.ToString());
    return nIs + nVal - 400;
  end Main;
end Program;
)";

const char* kAliasApp = R"(
module App;
import A.B as ab;
public class Program
  public static method Main(): int
    var nIs := 0;
    var nVal := 0;
    for var i in 0..<200 do
      var b := ab.Box<int>.Make(7);
      var o: Object := b;
      if o is ab.Box<int> then nIs := nIs + 1; end if;
      var v: int := b.Value + 1;
      if v = 8 then nVal := nVal + 1; end if;
    end for;
    Console.WriteLine(nIs.ToString());
    Console.WriteLine(nVal.ToString());
    return nIs + nVal - 400;
  end Main;
end Program;
)";

// §14.2 (v0.361): a generic class's `where` clause is checked at every
// instantiation site, in EVERY spelling. The bare spelling's check has been
// there since fix #3160; the qualified spelling's had to come with it (the
// qualified spelling's receiver is a type reference too, so it IS an
// instantiation site).
//
// The CONSTRAINT is on the class, so the qualified spelling must be refused
// with the SAME message the bare spelling is refused with — one rule, one
// message. Pre-fix the qualified spelling was not refused at all: it sailed
// past the constraint check and failed LATER, in codegen, with an
// IR-verification error ("Call parameter type does not match function
// signature!").
const char* kConstrainedQualified = R"(
module ModX;
public class Box<T> where T: INumber<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
  public static method Make(v: T): owned Box<T> => new Box<T>(v);
end Box;
public class Program
  public static method Main(): int
    var b := ModX.Box<string>.Make("x");
    return 0;
  end Main;
end Program;
)";

const char* kConstrainedBare = R"(
module ModX;
public class Box<T> where T: INumber<T>
  public Value: T;
  public constructor(v: T) Value := v; end constructor;
  public static method Make(v: T): owned Box<T> => new Box<T>(v);
end Box;
public class Program
  public static method Main(): int
    var b := Box<string>.Make("x");
    return 0;
  end Main;
end Program;
)";

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran
// (a toolchain SKIP fails the row instead of passing it silently), it exited
// normally with the program's own exit code and the exact expected output,
// and neither AddressSanitizer nor the runtime's §28.9 over-release check
// fired.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("refcount over-release") ==
                      std::string::npos);
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes,
                                                   leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The two rows' expected output: 200 type tests answered TRUE, 200 reads of
// `b.Value` answered 8.
const char* kExpected = "200\n200\n";

}  // namespace

// §2.7 rule 2 + §14.1 + §12.7 (v0.361): the CURRENT module's own name
// qualifies a generic type whose static member is called with EXPLICIT type
// arguments, and the instantiation is the one the BARE spelling produces.
//
// BEFORE the fix: "operator `+` is not defined for type `?`" — the receiver's
// type arguments were dropped, so `b.Value` had no type. AFTER the fix: the
// program compiles, runs, prints the expected output, and leaks nothing.
BEZEL_TEST(modqual_generic_static_targs_10625,
           own_module_qualified_static_call_keeps_its_type_args_spec_2_7) {
    JitResult r = runAot(kOwnModule);
    didNotCrash(r, 0, std::string(kExpected));
    assertNoLeak(r);
}

// §2.7 rule 2 + §14.1 + §12.7 (v0.361): the IMPORTED module's name — the
// spelling §2.7 rule 2 names first — qualifies a generic type whose static
// member is called with EXPLICIT type arguments.
//
// BEFORE the fix: the same "operator `+` is not defined for type `?`"
// refusal. AFTER the fix: the program compiles, runs, prints the expected
// output, and leaks nothing.
BEZEL_TEST(modqual_generic_static_targs_10625,
           imported_module_qualified_static_call_keeps_its_type_args_spec_2_7) {
    JitResult r = runAotModules(
        {ModuleSource{"Lib", kImportedLib}, ModuleSource{"App", kImportedApp}},
        "App");
    didNotCrash(r, 0, std::string(kExpected));
    assertNoLeak(r);
}

// §2.7 rule 2 ("the LONGEST dotted prefix of the chain") + §14.1 + §12.7
// (v0.361): a DOTTED module name qualifies the same generic type.
//
// BEFORE the fix: the same "operator `+` is not defined for type `?`"
// refusal. AFTER the fix: the program compiles, runs, prints the expected
// output, and leaks nothing.
BEZEL_TEST(modqual_generic_static_targs_10625,
           dotted_module_qualified_static_call_keeps_its_type_args_spec_2_7) {
    JitResult r = runAotModules(
        {ModuleSource{"A.B", kDottedLib}, ModuleSource{"App", kDottedApp}},
        "App");
    didNotCrash(r, 0, std::string(kExpected));
    assertNoLeak(r);
}

// §2.2 ("The alias is an additional *qualifier*, not a rename") + §14.1 +
// §12.7 (v0.361): an IMPORT ALIAS qualifies the same generic type.
//
// BEFORE the fix: the same "operator `+` is not defined for type `?`"
// refusal. AFTER the fix: the program compiles, runs, prints the expected
// output, and leaks nothing.
BEZEL_TEST(modqual_generic_static_targs_10625,
           import_alias_qualified_static_call_keeps_its_type_args_spec_2_2) {
    JitResult r = runAotModules(
        {ModuleSource{"A.B", kDottedLib}, ModuleSource{"App", kAliasApp}},
        "App");
    didNotCrash(r, 0, std::string(kExpected));
    assertNoLeak(r);
}

// §14.2 (v0.361): the qualified spelling is an instantiation site too, so it
// enforces the class's `where` clause — with the SAME message the bare
// spelling refuses it with (one rule, one message).
//
// BEFORE the fix: the qualified spelling was NOT refused at the constraint
// check at all; it failed later, in codegen, with an IR-verification error.
BEZEL_TEST(modqual_generic_static_targs_10625,
           qualified_spelling_enforces_generic_constraints_like_the_bare_one_spec_14_2) {
    JitResult qual = runAot(kConstrainedQualified);
    JitResult bare = runAot(kConstrainedBare);
    // Both spellings are refused at COMPILE time ...
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(qual));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(bare));
    // ... with the SAME §14.2 message ...
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        qual, "type argument `string` does not satisfy the constraint "
              "`where T: INumber<T>`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        bare, "type argument `string` does not satisfy the constraint "
              "`where T: INumber<T>`"));
    // ... and neither spelling runs.
    BEZEL_EXPECT_FALSE(qual.ran);
    BEZEL_EXPECT_FALSE(bare.ran);
}

}  // namespace bezel::module
