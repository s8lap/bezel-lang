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
// iterations).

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
