// Spec-derived regression tests for issue #10508 — inside an `extension`
// block, the block's OWN member could not be named UNQUALIFIED: the bare
// spelling was an "unresolved identifier" while the `this.`-qualified
// spelling resolved (§26.1 / §2.7 *Enclosing-type members* / §26.5, v0.361).
//
// THE RULE. §26.1 (v0.361): "Inside the block, methods and computed
// properties are written as if they were instance members. `this` refers to
// the receiver." §2.7 (v0.361) rule 1's *Enclosing-type members*: "Inside a
// type's bodies, the enclosing type's accessible members (inherited included;
// instance and static, ...) participate in rule 1's bare-name lookup at a
// position fixed by the name's syntactic shape, decided before any lookup."
// The bare-value-read and bare-callee rows of that table rank the enclosing
// type's member "between local scope and module declarations". §26.1 writes
// the block's members as instance members, so the block's own members are in
// scope for each other by their BARE names, exactly as a class's own members
// are — and the bare spelling must answer EXACTLY as the `this.`-qualified
// one does.
//
// The extended type's OWN member of that name still wins, because §26.5
// rule 1 (v0.361) commits instance resolution: "If the receiver's type
// declares no instance member of that name, the compiler searches the current
// module and all imported modules ... for extension blocks on `x`'s type ...".
// That is the rule the `this.`-qualified spelling obeys too, so the two
// spellings agree on the member, the overload set (§22.6) and the §26.5.1
// specificity ranking.
//
// MEASURED on the base of this branch (r30-c1), every extension-only program
// below was REJECTED with "unresolved identifier `Twice`" — the bare name
// reached no scope at all inside the block. The rows are therefore RED on
// that base.
//
// The programs are the issue's repro with the §28.14-dependent part removed:
// the issue's literal program passes the bare method group to a `scoped`
// parameter, and that admission is a SEPARATE defect (#10474, another lane).
// This lane's defect is the NAME RESOLUTION — sema emitted "unresolved
// identifier" before the ownership pass ever saw the capture — so the rows
// below use plain calls and a NON-`scoped` function-typed parameter, which
// exercise the same name resolution without depending on #10474.
//
// The first row is on the CHECKED AOT path (ASan over the generated module
// plus LeakSanitizer at exit), looped 200 times: it is the one check a
// conformance-corpus case cannot express (a per-call leak over 200
// iterations). The fix-forward's row `object_extension_bare_result_case_
// admitted` is the suite's second such boundary control (the `Result` case
// the bare name builds carries a payload, so a per-call leak is the check a
// corpus case cannot express there either).

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// Every diagnostic the harness produced, concatenated — the sanitizer report
// the checked AOT harness embeds in the diagnostic message when ASan / LSan
// fires (the pattern the neighbouring leak rows use).
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// THE ISSUE'S REPRO, in the shape that does not depend on #10474: inside an
// `extension int` block, one member calls another member of the SAME block
// by its BARE name. On the base this was rejected with "unresolved
// identifier `Twice`"; the program now compiles, runs, and prints the value
// the bare call computes.
//
// The row is on the CHECKED AOT path and loops 200 times so that a per-call
// leak cannot hide under the sanitizer's noise.
BEZEL_TEST(sema_extension_own_member_bare_name_10508,
           issue_repro_bare_member_call_runs) {
    auto r = runAotChecked(R"bzl(module M;
extension int
  public method Twice(): int => this * 2;
  public method Quad(): int => Twice() * 2;
end;
class C
  public static method Main(): int
    var r := (3);
    var total := 0;
    for var i in 0..<200 do
      total := total + r.Quad();
    end for;
    Console.WriteLine(total);
    Console.WriteLine(r.Quad());
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("2400\n12\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// The extension-over-a-RECORD twin of the row above: the gap was not a
// primitive-receiver artefact — an extension over a user-declared record
// block rejected the bare spelling of its own member identically.
BEZEL_TEST(sema_extension_own_member_bare_name_10508,
           record_extension_bare_member_call_runs) {
    auto r = runAot(R"bzl(module M;
public record R(X: int);
extension R
  public method Twice(): int => this.X * 2;
  public method Quad(): int => Twice() * 2;
end;
class C
  public static method Main(): int
    var r := new R(3);
    Console.WriteLine(r.Quad());
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("12\n"));
}

// A bare METHOD GROUP (§27.6) formed from the block's own member and passed
// to a NON-`scoped` function-typed parameter — the shape the issue's repro
// used, with the `scoped` admission (#10474) left out of the picture. The
// formed reference is a BOUND reference: the receiver is the block's `this`
// (§27.6), so the value it computes is the receiver's doubled value.
BEZEL_TEST(sema_extension_own_member_bare_name_10508,
           bare_method_group_formation_runs) {
    auto r = runAot(R"bzl(module M;
public class H
  public method Apply(f: () -> int): int => f();
end H;
extension int
  public method Twice(): int => this * 2;
  public method Make(): int => new H().Apply(Twice);
end;
class C
  public static method Main(): int
    var r := (3);
    Console.WriteLine(r.Make());
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("6\n"));
}

// A GENERIC extension block (§26.4): the block-level type parameter is in
// scope throughout the block, and the bare spelling of the block's own
// member resolves against it like any other member.
BEZEL_TEST(sema_extension_own_member_bare_name_10508,
           generic_extension_bare_member_call_runs) {
    auto r = runAot(R"bzl(module M;
public class Box<T>
  public V: T;
  public constructor(v: T) V := v; end constructor;
end Box;
extension Box<T>
  public method Twice(): T => this.V;
  public method Quad(): T => Twice();
end;
class C
  public static method Main(): int
    var b := new Box<int>(21);
    Console.WriteLine(b.Quad());
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("21\n"));
}

// An extension over an INTERFACE (§26.2): the bare spelling of the block's
// own member resolves here too, with the interface's own surface as the
// receiver.
BEZEL_TEST(sema_extension_own_member_bare_name_10508,
           interface_extension_bare_member_call_runs) {
    auto r = runAot(R"bzl(module M;
public interface I
  method Value(): int;
end I;
public class K: I
  public method Value(): int => 5;
end K;
extension I
  public method Twice(): int => this.Value() * 2;
  public method Quad(): int => Twice();
end;
class C
  public static method Main(): int
    var k := new K();
    Console.WriteLine(k.Quad());
    return 0;
  end Main;
end C;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("10\n"));
}

// fix-forward #10508 (§8.1 / §26.5 rule 1 / §35.3, v0.361): the BARE-NAME
// path inside an `extension` block must be SILENT about the receiver's
// closed surface.
//
// THE DEFECT. The extension arm of `ExprTC::lookupName` asks the §26.5
// search with `reportAmbiguity=true` for EVERY bare name that reaches the
// module-scope rank. Inside an `extension Object` block that search draws
// the §8.1 CLOSED-SURFACE refusal — "no member `Error` on type `Object`:
// `Object`'s public surface is exactly `GetType`, `Equals`, `GetHashCode`,
// `ToString` and the static `ReferenceEquals`" — as a SIDE EFFECT, even for
// names the extension arm has no business with and that a LATER rule
// resolves correctly.
//
// §8.1 (v0.361) closes the root `Object`'s public surface ("The declaration
// above defines the public surface"), and §26.5 rule 1 commits the instance
// lookup — but both are about a MEMBER RESOLUTION ("does the receiver have a
// member `X`?"). The bare name asks a different question (§2.7 rule 1:
// "which declaration of this name is in scope?"), and the extension arm is
// only ONE of its candidate sources: the name may be a local, a parameter, a
// module declaration, or a declared-result case (§35.3's bare `N(args)` /
// bare `N` reading). The closed surface of `Object` decides none of those.
//
// MEASURED. The rows below are REJECTED on the tip of the rejected fix
// (`b3a7cc987`) with the §8.1 wording, and REJECTED on the base
// (`r30-c1`) with "unresolved identifier" — the bare spelling reached no
// scope there at all. They compile and run with the fix.
//
// The rows keep the ISSUE'S REPRO in them (the block's OWN member reached by
// its bare name) so that they are red on the base as well: the shape they
// add is the bare `Ok` / `Error` and the bare user-choice cases.

// An `extension Object` block whose method returns a `Result` — the bare
// `Ok(1)` / `Error("empty")` are §35.3's DECLARED-RESULT case readings, and
// the bare `Parse` / `Twice` are the block's own members by their bare
// names (the issue's repro).
//
// The row is on the CHECKED AOT path and loops 200 times, so a per-call leak
// cannot hide under the sanitizer's noise.
BEZEL_TEST(sema_extension_own_member_bare_name_10508,
           object_extension_bare_result_case_admitted) {
    auto r = runAotChecked(R"bzl(module M;
extension Object
  public method Twice(): int => 2;
  public method Parse(s: string): Result<int, string>
    if s = "" then return Error("empty"); end if;
    return Ok(1);
  end Parse;
  public method Use(): int
    var r := Parse("x");
    if r.IsOk() then return Twice(); end if;
    return 0;
  end Use;
end;
public class Q
  public constructor() end constructor;
end Q;
public static class Program
  public static method Main(): int
    var q := new Q();
    var total := 0;
    for var i in 0..<200 do
      total := total + q.Use();
    end for;
    Console.WriteLine(total);
    Console.WriteLine(q.Use());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("400\n2\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// The USER-CHOICE twin of the row above: a user-declared choice `Res` with
// a payload case `Good(n: int)` and a payload-free case `Bad`. Inside the
// `extension Object` block, `Good(3)` / `Bad` are §35.3's declared-result
// case readings (the block's methods declare `Res` as their result type),
// and the bare `Pick2` / `Twice` are the block's own members.
BEZEL_TEST(sema_extension_own_member_bare_name_10508,
           object_extension_bare_user_choice_case_admitted) {
    auto r = runAot(R"bzl(module M;
public choice Res
  Good(n: int),
  Bad;
end Res;
extension Object
  public method Twice(): int => 2;
  public method Pick2(): Res => Good(3);
  public method Pick3(): Res => Bad;
  public method Pick4(): Res
    return Good(4);
  end Pick4;
  public method Use(): int
    if Pick2() = Res.Good(3) then return Twice(); end if;
    return 0;
  end Use;
end;
public class Q
  public constructor() end constructor;
end Q;
public static class Program
  public static method Main(): int
    var q := new Q();
    var total := 0;
    for var i in 0..<200 do
      total := total + q.Use();
    end for;
    Console.WriteLine(total);
    Console.WriteLine(q.Use());
    Console.WriteLine(q.Pick2() = Res.Good(3));
    Console.WriteLine(q.Pick3() = Res.Bad);
    Console.WriteLine(q.Pick4() = Res.Good(4));
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("400\n2\nTrue\nTrue\nTrue\n"));
}

// The SECOND BEHAVIOUR FLIP the fix-forward names: a BARE CALLEE whose name
// is both a member of the enclosing `extension` block and a module-level
// TYPE.
//
// §2.7 (v0.361) rule 1's table, *Bare callee* row (`Helper();`): the
// enclosing type's accessible members rank "between local scope and module
// declarations" — "a callee is not a receiver". §26.1 (v0.361) writes the
// block's members as instance members, so the block's own `Config` answers
// the bare `Config()` exactly as a class's own member answers the same
// spelling in the class's own body.
//
// On the base this program was REJECTED: the bare `Config` reached no scope
// but the module's declarations, so it named the module-level CLASS `Config`,
// and a call of a type is a construction ("constructed with `new`"). The row
// is therefore RED on the base and GREEN with the fix — it pins the flip.
BEZEL_TEST(sema_extension_own_member_bare_name_10508,
           block_member_bare_callee_outranks_module_type) {
    auto r = runAot(R"bzl(module M;
public class Config
  public constructor() end constructor;
  public method Id(): int => 100;
end Config;
extension int
  public method Config(): int => this + 1;
  public method Use(): int => Config();
end;
public static class Program
  public static method Main(): int
    var r := 3;
    Console.WriteLine(r.Use());
    return 0;
  end Main;
end Program;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\n"));
}
