// fix #10550 (spec §12, v0.361): two GENERIC interfaces that inherit from
// EACH OTHER (`IA<T>: IB<T>` and `IB<T>: IA<T>`) hang the compiler instead of
// being refused as a §12.10 circular inheritance.
//
// SPEC BASIS (QUOTED, v0.361 — spec §12, "Inheritance").
//   "No type may, directly or transitively, list itself among its base
//   classes" — the compiler's own §12.10 diagnostic (TypeResolution_Checks.cpp,
//   `checkCycleFrom`) is "circular inheritance detected at `IA` — base-type
//   chain re-enters this type (circular inheritance is ill-formed: the
//   dispatch model of §12 presupposes a well-founded base chain)".
//
// THE DEFECT. The §12.10 cycle check itself WOULD catch this shape — it is the
// same back-edge the SELF-inheriting shape (`IA<T>: IA<T>`) trips — but the
// hang was in what runs BEFORE it: the base-type-chain walk that resolves a
// NESTED type name through the enclosing type's bases
// (`Resolver::findInheritedNestedType`, TypeResolution_Names.cpp) had NO cycle
// guard, so it followed IA → IB → IA → IB forever.
//
// MEASURED (base r30-c1 = 6eecebb0c, the compiler this lane measured):
//   - the repro below HANGS: the compile never returns, the process is killed
//     at the cap with rc=124 and NO output (the RSS stays flat — a busy loop,
//     not memory growth);
//   - the backtrace (gdb, attached to the hung compile) is
//     `findInheritedNestedType` → `lookupBareTypeName` → `resolveNamed` →
//     `resolveType` → `resolveTypeDecl`.
//
// Every row below FAILS on r30-c1 (the base): the compile TIMES OUT there
// (the harness kills it and reports the timeout, not the §12.10 diagnostic),
// so the row fails. The rows that must STAY rejected (the SELF-inheriting
// shape, which the base already refuses cleanly) are in the lane's
// corpus-candidates directory, not here: a program that is green on the base
// pins nothing.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The issue's repro, VERBATIM (the interface bodies written on several lines,
// which is the same declaration).
const char* kIssueRepro = R"bzl(
module P;
public interface IA<T>: IB<T>
  method Get(v: T): int;
end IA;
public interface IB<T>: IA<T>
  method Put(v: T): int;
end IB;
public class Impl: IA<int>, IA<string>
  public constructor()
  end constructor;
  public method Get(v: int): int
    return v;
  end Get;
  public method Get(v: string): int
    return 2;
  end Get;
  public method Put(v: int): int
    return v;
  end Put;
  public method Put(v: string): int
    return 2;
  end Put;
end Impl;
public class Prog
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(1);
  end Main;
end Prog;
)bzl";

}  // namespace

// ---------------------------------------------------------------------------
// R1 — ★ THE ISSUE'S REPRO. The mutual generic interface inheritance is a
// §12.10 circular inheritance, so the compile must be REFUSED with the
// cycle diagnostic at a real source location.
//
// Pre-fix (r30-c1): the compile HANGS — killed at the harness's compile
// deadline, with no diagnostic at all.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_interface_inheritance_cycle_10550,
           mutual_generic_interface_inheritance_is_refused_as_a_cycle) {
    JitResult r = runAot(kIssueRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "circular inheritance detected at `IA`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// ---------------------------------------------------------------------------
// R2 — the same mutual shape WITH a `where` clause on a member (the issue's
// second variant). The clause does not change the shape: the two interfaces
// still feed each other's base chain.
//
// Pre-fix (r30-c1): the compile HANGS, as R1's.
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_interface_inheritance_cycle_10550,
           mutual_generic_interface_inheritance_with_a_where_clause_is_refused) {
    JitResult r = runAot(R"bzl(
module P;
public interface IA<T>: IB<T>
  method Get(v: T): int;
  static method D<E>(e: E): int where E: IA<string>;
end IA;
public interface IB<T>: IA<T>
  method Put(v: T): int;
end IB;
public class Impl: IA<int>, IA<string>
  public constructor()
  end constructor;
  public method Get(v: int): int
    return v;
  end Get;
  public method Get(v: string): int
    return 2;
  end Get;
  public method Put(v: int): int
    return v;
  end Put;
  public method Put(v: string): int
    return 2;
  end Put;
end Impl;
public class Prog
  public static method Main()
    using var a := new Impl();
    Console.WriteLine(1);
  end Main;
end Prog;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "circular inheritance detected at `IA`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}

// ---------------------------------------------------------------------------
// R3 — the same mutual shape reached through the EXTENSION route: a member
// call on a receiver whose type is one of the two interfaces, where the
// compiler looks the member up by walking the receiver's base chain looking
// for an `extension` block.
//
// Pre-fix (r30-c1): the compile HANGS, as R1's — the extension-ancestor walk
// (`extensionFindMatchingAncestor`) had no cycle guard either, so it followed
// IA → IB → IA without end (gdb-measured).
// ---------------------------------------------------------------------------
BEZEL_TEST(sema_interface_inheritance_cycle_10550,
           mutual_generic_interface_inheritance_through_an_extension_is_refused) {
    JitResult r = runAot(R"bzl(
module P;
public interface IA<T>: IB<T>
  method Get(v: T): int;
end IA;
public interface IB<T>: IA<T>
  method Put(v: T): int;
end IB;
public class Holder
  public f: IA<int>;
end Holder;
extension IB
  public method Extra(x: int): int => 1;
end extension;
public class Prog
  public static method Main()
    var h := new Holder();
    Console.WriteLine(h.f.Extra(1));
  end Main;
end Prog;
)bzl");
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "circular inheritance detected at `IA`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
}
