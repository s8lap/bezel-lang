// fix #10495 (spec §14.2 *Constraints on overrides and interface
// implementations*, v0.361): an `override` that RESTATES the inherited
// `where` clause is admitted when the restated clause is the inherited set
// read in the deriving class's scope.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2, "Constraints on overrides and
// interface implementations").
//   "An `override` of a generic method, and a method implementing a generic
//   interface method ..., inherits the overridden or implemented declaration's
//   constraints. Omitting the `where` clauses is the recommended spelling and
//   means exactly the inherited set; the clauses may instead be restated in an
//   equivalent form — the same constraint set per type parameter, compared
//   order-insensitively and after type-alias resolution (§27.8) — for
//   readability."
//   "The two declarations' method-level type parameters, equal in number,
//   correspond by position (§11.2's *Generic members*), and the inherited set
//   is read under the implemented interface's or overridden base's
//   substitution, its method type parameters renamed positionally".
//
// THE DEFECT. The comparison read the IMMEDIATE base's clause AS WRITTEN IN
// THE BASE'S SCOPE (`IBox<X>`, `IBox<W>`) and compared it with the override's
// clause as written in the DERIVING class's scope (`IBox<Num>`): two
// different sets, so an exact restatement was rejected with "override of `Y`
// restates a `where S: ...` clause that differs from the inherited constraint
// set". A chained omission (the immediate base omitting the clause, §14.2's
// recommended spelling) made it worse: the comparison ran against the EMPTY
// set, so the intermediate level's substitution was lost entirely.
//
// Every row below FAILS on r30-c1 (the base): the program is REJECTED there
// with the §14.2 restatement diagnostic. The rows that must STAY rejected (a
// restatement that really differs) are in the lane's corpus-candidates
// directory, not here: a program that is green on the base pins nothing.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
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

// The issue's chain, VERBATIM: `G<X>` declares `where S: IBox<X>`, `G2<W>:
// G<W>` overrides `Y` and OMITS the clause (§14.2's recommended spelling),
// and `D: G2<Num>` overrides `Y` and RESTATES the inherited clause in the
// deriving class's scope — `where S: IBox<Num>`, which IS `G`'s `IBox<X>`
// read under `G2<W>: G<W>` (X := W) and `D: G2<Num>` (W := Num).
const char* kIssueRepro = R"bzl(
module App;
public interface IBox<T>
  static method Make(): owned T;
end IBox;
public class Num: IBox<Num>
  public constructor()
  end constructor;
  public static method Make(): owned Num => new Num();
end Num;
public class G<X>
  public constructor()
  end constructor;
  public virtual method Y<S>(a: S): int where S: IBox<X> => 1;
end G;
public class G2<W>: G<W>
  public constructor()
  end constructor;
  public override method Y<S>(a: S): int => 2;
end G2;
class D: G2<Num>
  public constructor()
  end constructor;
  public override method Y<S>(a: S): int where S: IBox<Num> => 5;
end D;
class P
  public static method Main(): int
    var d := new D();
    Console.WriteLine(d.Y(new Num()));
    return 0;
  end Main;
end P;
)bzl";

}  // namespace

// ---------------------------------------------------------------------------
// R1 — ★ THE ISSUE'S REPRO (verbatim, one module). The restated clause is the
// inherited set read in `D`'s scope, so §14.2 admits it and the program must
// compile and print 5.
//
// Pre-fix (r30-c1): REJECTED — "override of `Y` restates a `where S: ...`
// clause that differs from the inherited constraint set — omit the clause to
// inherit it exactly, or restate the identical set (§14.2)".
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_override_where_restated_inherited_set_10495,
           issue_repro_restating_the_inherited_where_clause_is_admitted) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}

// ---------------------------------------------------------------------------
// R2 — the same shape over a loop of 200 calls, on the CHECKED AOT path (ASan
// over the generated code): 200 allocations the compiler must discharge, so a
// disposal the fix disturbed would show up as 200 leaked allocations.
//
// Pre-fix (r30-c1): REJECTED at compile time, exactly as R1.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_override_where_restated_inherited_set_10495,
           issue_repro_over_200_calls_leaks_nothing) {
    JitResult r = runAotChecked(R"bzl(
module App;
public interface IBox<T>
  static method Make(): owned T;
end IBox;
public class Num: IBox<Num>
  public constructor()
  end constructor;
  public static method Make(): owned Num => new Num();
end Num;
public class G<X>
  public constructor()
  end constructor;
  public virtual method Y<S>(a: S): int where S: IBox<X> => 1;
end G;
public class G2<W>: G<W>
  public constructor()
  end constructor;
  public override method Y<S>(a: S): int => 2;
end G2;
class D: G2<Num>
  public constructor()
  end constructor;
  public override method Y<S>(a: S): int where S: IBox<Num> => 5;
end D;
class P
  public static method Main(): int
    var d := new D();
    var total := 0;
    for var i in 0..<200 do
      total := total + d.Y(new Num());
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end P;
)bzl");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1000\n"));
    BEZEL_EXPECT_TRUE(diagnosticText(r).find("ERROR: AddressSanitizer") ==
                      std::string::npos);
    assertNoLeak(r);
}

// ---------------------------------------------------------------------------
// R3 — the DIRECT one-level restatement: `D: G<Num>` overrides `G`'s `Y`
// with `where S: IBox<Num>`, which is `G`'s own `where S: IBox<X>` read under
// `G`'s substitution (X := Num). The same set, one level up.
//
// Pre-fix (r30-c1): REJECTED — the comparison read `IBox<X>` (the base's
// scope) against `IBox<Num>` (the deriving class's scope).
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_override_where_restated_inherited_set_10495,
           direct_one_level_restatement_is_admitted) {
    JitResult r = runAot(R"bzl(
module App;
public interface IBox<T>
  static method Make(): owned T;
end IBox;
public class Num: IBox<Num>
  public constructor()
  end constructor;
  public static method Make(): owned Num => new Num();
end Num;
public class G<X>
  public constructor()
  end constructor;
  public virtual method Y<S>(a: S): int where S: IBox<X> => 1;
end G;
class D: G<Num>
  public constructor()
  end constructor;
  public override method Y<S>(a: S): int where S: IBox<Num> => 5;
end D;
class P
  public static method Main(): int
    var d := new D();
    Console.WriteLine(d.Y(new Num()));
    return 0;
  end Main;
end P;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}

// ---------------------------------------------------------------------------
// R4 — the override renames the METHOD's own type parameter (`Y<U>`) and
// restates the clause under the new name (`where U: IBox<Num>`). §14.2: the
// two declarations' method-level type parameters "correspond by position", so
// the restatement is the same set.
//
// Pre-fix (r30-c1): REJECTED — the comparison read `IBox<X>` (the base's
// scope) against `IBox<Num>` (the deriving class's scope).
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_override_where_restated_inherited_set_10495,
           renamed_method_type_parameter_restatement_is_admitted) {
    JitResult r = runAot(R"bzl(
module App;
public interface IBox<T>
  static method Make(): owned T;
end IBox;
public class Num: IBox<Num>
  public constructor()
  end constructor;
  public static method Make(): owned Num => new Num();
end Num;
public class G<X>
  public constructor()
  end constructor;
  public virtual method Y<S>(a: S): int where S: IBox<X> => 1;
end G;
public class G2<W>: G<W>
  public constructor()
  end constructor;
  public override method Y<S>(a: S): int => 2;
end G2;
class D: G2<Num>
  public constructor()
  end constructor;
  public override method Y<U>(a: U): int where U: IBox<Num> => 5;
end D;
class P
  public static method Main(): int
    var d := new D();
    Console.WriteLine(d.Y(new Num()));
    return 0;
  end Main;
end P;
)bzl");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\n"));
}
