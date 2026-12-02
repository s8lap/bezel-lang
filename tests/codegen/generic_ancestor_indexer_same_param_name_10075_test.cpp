// Regression tests for issue #10075 -- an INHERITED generic indexer OVERRIDE
// whose BODY calls an ANCESTOR member is lowered with the MIDDLE class's
// same-spelled type parameter (`Mid<T>: B<Pair<T>>`, `E: Mid<long>`), so the
// call is made against the wrong instantiation and the module verifier aborts.
//
// WHAT THE DOCUMENTS REQUIRE: spec §14.1 / §14.2 / §23.4 (v0.361): a member
// declared on a generic ancestor runs at the bindings the base clauses fix for
// THAT ancestor's own parameters; the middle class's `T` is a different
// parameter that merely shares a spelling. §23.4: an indexer's accessor is a
// member of the class that DECLARES it, and its body is lowered against that
// class's own base-clause bindings.
//
// THE DEFECT: the accessor body is emitted by `ensureIndexerGetterFn` /
// `ensureIndexerSetterFn` under the AMBIENT substitution
// `accessorAncestorGenericSubst(cls, ...)` -- one flat, name-keyed map merged
// over EVERY ancestor level ("nearest ancestor wins"), so `Mid`'s `T := long`
// shadowed `B`'s `T := Pair<long>`. The PER-MEMBER substitution (the one that
// binds the DECLARING class's own parameters) is computed by the
// inherited-member call path, which recovers the class whose body is being
// emitted; that recovery answered for a method body, a lambda body and a
// specialized method body -- but NOT for an ACCESSOR body (an accessor
// function is in none of those collections). The callee was therefore typed
// under the ambient map: `B<long>::Get` (returning i64) where the accessor's
// declared type is `Pair<long>` (a pointer) --
//   "Function return type does not match operand type of return inst! ret i64"
// and the compile aborted.
//
// The FIX: the recovery now also answers for an accessor body, through
// `thisReceiverOwner()` -- the ONE recovery of "whose body is `this` in" -- so
// the substitution is per MEMBER (the class that declares the CALLED member),
// as §14.1 requires, and an accessor body may use members of ANY ancestor
// level.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::runAot;

namespace {

// Every diagnostic the harness produced, concatenated -- the sanitizer report
// the AOT harness embeds in the diagnostic message when ASan / LSan fires.
std::string diagnosticText(const bezel::test::JitResult& r) {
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
// and neither AddressSanitizer nor LeakSanitizer fired. `runAot` reports an
// abort and any sanitizer report as `ran == false`, so under the
// BEZEL_AOT_FORCE_SANITIZE=address sweep the two text checks below are the
// LEAK leg (the 200x loop is what makes a one-shot leak visible).
void expectClean(const std::string& program, const std::string& out) {
    auto r = runAot(program);
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

// The 200x loop's total: each round adds (5000000000 + 7) from the leaf's own
// indexer and (3 + 4) from the root-typed view of the same object.
const char* kExpected200 = "1000000002800\n";

// The issue's own repro, with the 200x loop the neighbours use (a one-shot
// repro can hide a wrong ABI). `B<T>` declares the members the leaf's
// accessor calls; `Mid<T>` spells its parameter like the root's; `E` is the
// non-generic leaf that overrides the indexer.
const char* kTwoLevels = R"BZL(
module Conf;
public record Pair<V>(A: V, B: V);
public class B<T>
  protected _a: T;
  public constructor(a: T) _a := a; end constructor;
  protected method Get(): T => _a;
  protected method Put(v: T) _a := v; end Put;
  public virtual property [i: int]: T
    get => _a;
    set => _a := value;
  end;
end B;
public class Mid<T>: B<Pair<T>>
  public constructor(a: Pair<T>) base(a); end constructor;
end Mid;
public class E: Mid<long>
  public constructor(a: Pair<long>) base(a); end constructor;
  public override property [i: int]: Pair<long>
    get => Get();
    set => Put(value);
  end;
end E;
public class Program
  public static method Main(): int
    var t: long := 0;
    for var r in 0..<200 do
      using var e := new E(new Pair<long>(1L, 2L));
      e[0] := new Pair<long>(5000000000L, 7L);
      var p := e[0];
      var b: B<Pair<long>> := e;
      b[0] := new Pair<long>(3L, 4L);
      var q := b[0];
      t := t + p.A + p.B + q.A + q.B;
    end for;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
)BZL";

// The THREE-LEVEL variant: two middle classes spell their parameter like the
// root's (`Mid0<T>: B<Pair<T>>`, `Mid<T>: Mid0<T>`), so the leaf's accessor
// body reaches a member two levels up whose `T` is `Pair<long>` while both
// middle levels' `T` is `long`.
const char* kThreeLevels = R"BZL(
module Conf;
public record Pair<V>(A: V, B: V);
public class B<T>
  protected _a: T;
  public constructor(a: T) _a := a; end constructor;
  protected method Get(): T => _a;
  protected method Put(v: T) _a := v; end Put;
  public virtual property [i: int]: T
    get => _a;
    set => _a := value;
  end;
end B;
public class Mid0<T>: B<Pair<T>>
  public constructor(a: Pair<T>) base(a); end constructor;
end Mid0;
public class Mid<T>: Mid0<T>
  public constructor(a: Pair<T>) base(a); end constructor;
end Mid;
public class E: Mid<long>
  public constructor(a: Pair<long>) base(a); end constructor;
  public override property [i: int]: Pair<long>
    get => Get();
    set => Put(value);
  end;
end E;
public class Program
  public static method Main(): int
    var t: long := 0;
    for var r in 0..<200 do
      using var e := new E(new Pair<long>(1L, 2L));
      e[0] := new Pair<long>(5000000000L, 7L);
      var p := e[0];
      var b: B<Pair<long>> := e;
      b[0] := new Pair<long>(3L, 4L);
      var q := b[0];
      t := t + p.A + p.B + q.A + q.B;
    end for;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
)BZL";

}  // namespace

// Row 1 -- the issue's literal repro (`Mid<T>: B<Pair<T>>`, `E: Mid<long>`
// overriding the indexer with `get => Get(); set => Put(value)`), 200x.
BEZEL_TEST(generic_ancestor_indexer_same_param_name_10075,
            indexer_override_calls_ancestor_member_200x) {
    expectClean(kTwoLevels, kExpected200);
}

// Row 2 -- the three-level variant (the same spelling at two middle levels).
BEZEL_TEST(generic_ancestor_indexer_same_param_name_10075,
            indexer_override_calls_ancestor_member_three_levels_200x) {
    expectClean(kThreeLevels, kExpected200);
}
