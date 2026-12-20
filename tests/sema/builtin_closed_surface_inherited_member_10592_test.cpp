// Regression test for issue #10592 -- the DECLARATION-LESS built-in surface
// lookup did not count the members a head INHERITS, so the standard library's
// own `IGrouping<TKey, T>` / `OwningSlotMap<T>` INHERITANCE was invisible and
// the refusal CLAIMED a documented member was absent.
//
// SPEC §26.5 "Member resolution" (v0.362), rule 2, verbatim:
//
//   "Where neither rule 1 nor this search supplies the name, nothing supplies
//    it."
//
// and rule 1, verbatim:
//
//   "If `x`'s declared type (or any base type) *declares* any instance member
//    named `Foo` -- of any arity, applicability, or accessibility -- instance
//    resolution is committed and extension blocks are **never consulted** for
//    that name on that receiver."
//
// ("or any base type" -- the inherited member is supplied.)
//
// STDLIB §5 "System.Collections.Linq" (v0.362), verbatim:
//
//   public interface IGrouping<TKey, T>: IEnumerable<T>
//     readonly property Key: TKey;
//   end IGrouping;
//
// STDLIB §4.12 "Borrowing enumeration interfaces" (v0.362), verbatim:
//
//   public interface IEnumerable<out T>
//     method GetEnumerator(): owned IEnumerator<T>;
//   end IEnumerable;
//
// STDLIB §4.21 "`OwningSlotMap<T>` and `SlotHandle`" (v0.362), verbatim:
//
//   public class OwningSlotMap<T>: IEnumerable<T>, IOwningEnumerable<T> where T: class
//
// So `GetEnumerator` IS a member of `IGrouping<TKey, T>` and of
// `OwningSlotMap<T>` -- INHERITED from `IEnumerable<T>` -- and rule 1's search
// DOES supply it.
//
// THE DEFECT. The closed-surface table (`BuiltinInstanceSurface`,
// `src/sema/ExprTypecheck_Exprs.cpp`) transcribed each head's own declaration
// block, but its INHERITANCE column was empty for every head except
// `FileStream: Stream`, so the inherited `GetEnumerator` was not on the
// surface the refusal reads. MEASURED on the base r30-c1 (`build/bezelc`, a
// fresh build of the base):
//
//   probe.bzl:6:22: no member `GetEnumerator` on built-in type `IGrouping`:
//   stdlib §5 (v0.361) declares `IGrouping` with a closed member surface and
//   `GetEnumerator` is not on it, no §26.5 extension block whose head applies
//   to `IGrouping` declares a member named `GetEnumerator`, and the universal
//   `ToString`/`Equals`/`GetHashCode`/`GetType` (§8.1) are its only other
//   members
//
// -- a FALSE claim about a member the standard library supplies by INHERITANCE,
// and a program the standard library admits.
//
// THE FIX. The table's inheritance column now carries the stdlib's own
// declared bases (as a LIST -- `OwningSlotMap<T>` inherits two interfaces),
// and the surface lookup FOLLOWS it: the inherited member is FOUND through the
// parent's own surface (the collection interfaces' surface counts the
// inherited members), never copied into the child's member list. The call
// therefore reaches the compiler's lowering, and `g.GetEnumerator()` over a
// grouping enumerates the group's own buffer (stdlib §5: "its elements are
// the grouping's own buffer") through the §29.11 wrap+clone shape the
// concrete collections' explicit `.GetEnumerator()` uses.
//
// THE ROWS.
//   * ROW 1 -- the issue's own repro, verbatim in shape: it now COMPILES and
//     RUNS, and prints each group's element sum. RED on the base (the program
//     was REFUSED).
//   * ROW 2 -- the leak leg: the same enumeration 200 times, so LeakSanitizer
//     has a signal (a one-shot leak can hide under the sanitizer's noise);
//     the enumerator is disposed at scope end (`using var e := ...`), the
//     grouping's array is owned by the GROUPING, and nothing leaks.
//   * ROW 3 -- the `OwningSlotMap<T>` half of the issue: the type is declared
//     SPEC-AHEAD-OF-IMPLEMENTATION (stdlib §4.21: "not implemented: no
//     member has a sema or codegen arm, and the runtime does not provide the
//     map"), so the program is STILL refused -- but the refusal must be the
//     TRUTHFUL one ("documented but not implemented by this compiler", #2457),
//     never the false claim that the name is not on the surface. RED on the
//     base (the base made that false claim).
//
// The MUST-STILL-REFUSE shape (an unknown member of a grouping) is GREEN on
// the base and is left to the conformance corpus (see the lane's
// `corpus-candidates/`), not to a gtest row.
#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"  // checkedToolchainSkipped
#include "support/aot_support.hpp"          // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::aot_detail::hasSanitizerReport;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The issue's own repro, verbatim in shape: `xs.GroupBy(lambda(x) => x)` over
// [1, 2, 3, 1] yields the groups {1: [1, 1], 2: [2], 3: [3]}, and each group
// is enumerated through its INHERITED `GetEnumerator()` (stdlib §5 / §4.12).
// The sums are 2, 2 and 3.
const char* kIssueRepro =
    "module M;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    var xs: Array<int> := [1, 2, 3, 1];\n"
    "    for var g in xs.GroupBy(lambda(x) => x) do\n"
    "      using var e := g.GetEnumerator();\n"
    "      var n := 0;\n"
    "      while e.MoveNext() do\n"
    "        n := n + e.Current;\n"
    "      end while;\n"
    "      Console.WriteLine(n.ToString());\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The leak leg: the same enumeration 200 times (a fresh grouping set each
// time), so LeakSanitizer has a signal. The total is 200 * (2 + 2 + 3) = 1400
// -- over 255, so it is on stdout, not in the exit code.
const char* kLeakLeg =
    "module M;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    var total := 0;\n"
    "    for var i in 0..<200 do\n"
    "      var xs: Array<int> := [1, 2, 3, 1];\n"
    "      for var g in xs.GroupBy(lambda(x) => x) do\n"
    "        using var e := g.GetEnumerator();\n"
    "        var n := 0;\n"
    "        while e.MoveNext() do\n"
    "          n := n + e.Current;\n"
    "        end while;\n"
    "        total := total + n;\n"
    "      end for;\n"
    "    end for;\n"
    "    Console.WriteLine(total.ToString());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The `OwningSlotMap<T>` half of the issue (stdlib §4.21): the receiver is a
// PARAMETER typed at the declaration-less built-in, so the call reaches the
// surface lookup. The type itself is spec-ahead-of-implementation, so the
// program stays refused -- with the TRUTHFUL diagnostic.
const char* kSlotMapRepro =
    "module M;\n"
    "class C\n"
    "  public static method Take(m: OwningSlotMap<int>): int\n"
    "    using var e := m.GetEnumerator();\n"
    "    var n := 0;\n"
    "    while e.MoveNext() do\n"
    "      n := n + e.Current;\n"
    "    end while;\n"
    "    return n;\n"
    "  end Take;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The BARE §27.6 method-reference spelling of the INHERITED member of a head
// that has NO implementation at all (stdlib §4.21). The reference is on the
// head's surface (the standard library declares it by inheritance), but there
// is no implementation to form a FUNCTION VALUE from: before the fix the
// reference was admitted, codegen degraded the local to a ZERO function value
// behind #2434's warning, and calling it SEGV'd (exit 139; under ASan: "SEGV
// on unknown address 0x000000000008"). The call of the reference is IN the
// program on purpose: the row pins that the programme is refused, so the
// crash is unreachable.
const char* kSlotMapBareRef =
    "module M;\n"
    "class C\n"
    "  public static method Take(m: OwningSlotMap<int>): int\n"
    "    var f: () -> int := m.GetEnumerator;\n"
    "    Console.WriteLine(f());\n"
    "    return 0;\n"
    "  end Take;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The same shape for the OTHER inherited member (stdlib §4.13's
// `GetOwningEnumerator`, inherited from `IOwningEnumerable<T>`).
const char* kSlotMapBareOwningRef =
    "module M;\n"
    "class C\n"
    "  public static method Take(m: OwningSlotMap<int>): int\n"
    "    var f: () -> int := m.GetOwningEnumerator;\n"
    "    Console.WriteLine(f());\n"
    "    return 0;\n"
    "  end Take;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The `?.` spelling of the same bare reference (language spec §7.5 rule 2:
// "`x?.M` resolves `M` as `x.M` does" -- the two spellings of ONE member must
// agree). It was the same hole: admitted, degraded, and a crash when called.
const char* kSlotMapBareNullCondRef =
    "module M;\n"
    "class C\n"
    "  public static method Take(m: OwningSlotMap<int>): int\n"
    "    var f: () -> int := m?.GetEnumerator;\n"
    "    Console.WriteLine(f());\n"
    "    return 0;\n"
    "  end Take;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The `?.` CALL spelling of the INHERITED member (language spec §7.5 rule 2:
// the `?.` spelling of a member access resolves the member "exactly as the
// call `v.Scaled()` is", §26.5 rule 2). The `.` CALL spelling is refused --
// codegen's #2457 backstop draws it -- and the `?.` spelling reached neither
// that arm nor a sema refusal: the `?.` call's typing goes through the
// SPECULATIVE twin in typeCall, whose diagnostics are DISCARDED. So the
// programme was ADMITTED: the local degraded to a ZERO value behind #2434's
// backstop and the enumeration silently yielded nothing, where the `.`
// spelling refuses. The member is read here so the shape is the one a
// program would write.
const char* kSlotMapNullCondCall =
    "module M;\n"
    "class C\n"
    "  public static method Take(m: OwningSlotMap<int>): int\n"
    "    var e := m?.GetEnumerator();\n"
    "    Console.WriteLine(\"got\");\n"
    "    return 0;\n"
    "  end Take;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The same for the OTHER inherited member (stdlib §4.13's
// `GetOwningEnumerator`, inherited from `IOwningEnumerable<T>`).
const char* kSlotMapNullCondOwningCall =
    "module M;\n"
    "class C\n"
    "  public static method Take(m: OwningSlotMap<int>): int\n"
    "    var e := m?.GetOwningEnumerator();\n"
    "    Console.WriteLine(\"got\");\n"
    "    return 0;\n"
    "  end Take;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The SIBLING diagnostic of the closed-surface refusal: the bare read of an
// undeclared name on an `IGrouping` receiver (language spec §27.6, #6740).
// After fix #10592 the grouping's surface is `Key` PLUS the member it INHERITS
// from `IEnumerable<T>` (`GetEnumerator`, stdlib §4.12), so the message that
// enumerates the surface must name the inherited member too -- the review's
// finding F2, the same incompleteness the issue itself removed from the
// closed-surface refusal.
const char* kGroupingBareUnknownMember =
    "module M;\n"
    "class C\n"
    "  public static method Main(): int\n"
    "    var xs: Array<int> := [1, 2, 3, 1];\n"
    "    for var g in xs.GroupBy(lambda(x) => x) do\n"
    "      var n := g.Nope;\n"
    "      Console.WriteLine(n.ToString());\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// Every diagnostic's text, one per line -- the input the leak census reads.
std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// The program ran to completion: it compiled, the sanitizer leg really ran (a
// toolchain SKIP fails the row instead of passing it silently), it exited with
// the program's own exit code, it printed EXACTLY the expected output, and
// neither AddressSanitizer nor LeakSanitizer fired.
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
    BEZEL_EXPECT_FALSE(hasSanitizerReport(diagnosticText(r)));
}

// LeakSanitizer counted nothing: 0 leaked allocations, 0 leaked bytes. LSan
// prints a SUMMARY line only when it finds a leak, so "no summary" is 0.
void assertNoLeak(const JitResult& r) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    const std::string text = diagnosticText(r);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The BARE (§27.6) method reference to a member a head INHERITS and has no
// implementation for is refused at the FORMATION: fix #6784's rule ("until a
// function value can be formed for the structural member, the formation is
// rejected, located, never a crash"). The refusal must be LOCATED (a real
// source position), and it must NOT be the base's false claim -- the member IS
// on the head's surface (the standard library declares it by inheritance,
// stdlib §4.12 / §4.13), so a refusal that says "is not on it" would be the
// very falsehood #10592 removed.
void expectBareInheritedRefRejected(const std::string& src,
                                    const std::string& member) {
    const JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ("a bare reference to `" + member +
            "` (language spec \xC2\xA7""27.6) is not yet supported on "
            "`OwningSlotMap<T>`").c_str()));
    bool sawFalseClaim = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("`" + member + "` is not on it") != std::string::npos)
            sawFalseClaim = true;
    }
    BEZEL_EXPECT_FALSE(sawFalseClaim);
}

// The `?.` CALL spelling of an INHERITED member of a head with NO
// implementation is refused at the FORMATION, like the bare spelling: the
// member is on the head's surface (the standard library declares it by
// inheritance), but no implementation exists to produce the value, so the
// value must not be formed at all. The refusal names the base the member is
// inherited from and says the compiler does not implement it -- and it is
// NOT the base's false claim ("`GetEnumerator` is not on it").
void expectUnimplementedInheritedCallRejected(const std::string& src,
                                               const std::string& member,
                                               const std::string& base) {
    const JitResult r = runAot(src);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, ("`" + member + "` on `OwningSlotMap<T>` is documented by stdlib "
            "\xC2\xA7""4.21 -- it is inherited from `" + base + "`").c_str()));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "NOT IMPLEMENTED by this compiler (#2457)"));
    bool sawFalseClaim = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("`" + member + "` is not on it") != std::string::npos)
            sawFalseClaim = true;
    }
    BEZEL_EXPECT_FALSE(sawFalseClaim);
}

// stdlib §6.10 / §2.10 (v0.363): the `?.` CALL spelling of a `TaskScope`'s
// INHERITED `DisposeAsync` (`public class TaskScope: IAsyncDisposable`),
// over a BORROWED receiver -- stdlib §6.10: "`Dispose()` or a direct
// `DisposeAsync()` through one is a compile error (language spec §28.6)".
const char* kTaskScopeNullCondCall =
    "module M;\n"
    "class C\n"
    "  public static method Take(ts: TaskScope): int\n"
    "    var t := ts?.DisposeAsync();\n"
    "    Console.WriteLine(\"got\");\n"
    "    return 0;\n"
    "  end Take;\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(\"ok\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The BARE `?.` spelling of the same member, formed over the OWNING
// `await using var` binding (stdlib §6.10's one admitted production) and then
// CALLED -- the receiver is NOT a borrow, so a §28.6 "no borrow reaches a
// disposal path" arm could not refuse it.
const char* kTaskScopeBareNullCondOwner =
    "module M;\n"
    "class C\n"
    "  public static async method Main(): Task<int>\n"
    "    await using var ts := new TaskScope();\n"
    "    var f := ts?.DisposeAsync;\n"
    "    Console.WriteLine(\"before call\");\n"
    "    f();\n"
    "    Console.WriteLine(\"after call\");\n"
    "    await ts.Join();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// No error diagnostic carries the base's false claim that `member` is not on
// the head's surface.
bool sawNotOnItClaim(const JitResult& r, const std::string& member) {
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("`" + member + "` is not on it") != std::string::npos)
            return true;
    }
    return false;
}

}  // namespace

// §26.5 rule 1 / stdlib §5 / §4.12 (v0.362): the issue's own repro. On the
// base the program was REFUSED with a false claim ("`GetEnumerator` is not on
// it"); now it compiles, runs, and prints each group's element sum (2, 2, 3).
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           igrouping_inherited_getenumerator_runs_stdlib_5_4_12) {
    const JitResult r = runAot(kIssueRepro);
    ranAndPrinted(r, "2\n2\n3\n");
}

// The leak leg: 200 enumerations of 200 grouping sets. The enumerator is
// disposed at scope end; the grouping's element array is owned by the
// GROUPING, so nothing leaks and nothing is freed twice.
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           igrouping_inherited_getenumerator_no_leak_stdlib_5_4_12) {
    const JitResult r = runAotChecked(kLeakLeg);
    ranAndPrinted(r, "1400\n");
    assertNoLeak(r);
}

// §26.5 rule 1 / stdlib §4.21 (v0.362): the `OwningSlotMap<T>` half of the
// issue. The type is spec-ahead-of-implementation (stdlib §4.21), so the
// program is still refused -- but the refusal must be the TRUTHFUL one
// ("documented but not implemented by this compiler", #2457) and NOT the false
// claim that the standard library does not declare the name.
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           slotmap_inherited_getenumerator_refused_as_unimplemented_stdlib_4_21) {
    const JitResult r = runAot(kSlotMapRepro);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    bool sawTruthful = false;
    bool sawFalseClaim = false;
    for (const auto& d : r.diagnostics.diagnostics()) {
        if (d.severity != bezel::Severity::Error) continue;
        if (d.message.find("not implemented by this compiler") != std::string::npos)
            sawTruthful = true;
        if (d.message.find("`GetEnumerator` is not on it") != std::string::npos)
            sawFalseClaim = true;
    }
    BEZEL_EXPECT_TRUE(sawTruthful);
    BEZEL_EXPECT_FALSE(sawFalseClaim);
}

// §27.6 / stdlib §4.21 (v0.363): the BARE method-reference spelling of the
// INHERITED `GetEnumerator` (stdlib §4.12, via `IEnumerable<T>`). The member
// is on the head's surface, but the head has NO implementation (stdlib §4.21:
// "not implemented: no member has a sema or codegen arm"), so no function
// value can be formed for the reference: the FORMATION is refused, located,
// never a crash (#6784's rule). RED before the fix: the reference was
// admitted, degraded to a zero function value (#2434) and the call SEGV'd.
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           slotmap_bare_getenumerator_reference_rejected_stdlib_4_21_27_6) {
    expectBareInheritedRefRejected(kSlotMapBareRef, "GetEnumerator");
}

// The same for the OTHER inherited member (stdlib §4.13's
// `GetOwningEnumerator`, via `IOwningEnumerable<T>`).
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           slotmap_bare_getowningenumerator_reference_rejected_stdlib_4_21_27_6) {
    expectBareInheritedRefRejected(kSlotMapBareOwningRef, "GetOwningEnumerator");
}

// The `?.` spelling of the same bare reference (language spec §7.5 rule 2:
// "`x?.M` resolves `M` as `x.M` does"). It was the same hole, and it must be
// the same refusal.
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           slotmap_bare_nullcond_getenumerator_reference_rejected_stdlib_4_21_27_6) {
    expectBareInheritedRefRejected(kSlotMapBareNullCondRef, "GetEnumerator");
}

// §26.5 rule 2 / §7.5 / stdlib §4.21 / §4.12 (v0.363): the `?.` CALL
// spelling of the INHERITED `GetEnumerator`. The `.` CALL spelling is refused
// (codegen's #2457 backstop), and the `?.` spelling reached NEITHER that arm
// nor a sema refusal -- the `?.` call's typing goes through the SPECULATIVE
// twin in typeCall, whose diagnostics are DISCARDED -- so the programme was
// ADMITTED: the local degraded to a ZERO value behind #2434's backstop and
// the enumeration silently yielded nothing. §26.5 rule 2: the `?.` spelling
// "resolves its member exactly as the call does", so it must answer as the
// `.` spelling does. RED before the fix (the programme compiled).
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           slotmap_nullcond_call_getenumerator_rejected_stdlib_4_21) {
    expectUnimplementedInheritedCallRejected(kSlotMapNullCondCall,
                                              "GetEnumerator", "IEnumerable<T>");
}

// The same for the OTHER inherited member (stdlib §4.13's
// `GetOwningEnumerator`, via `IOwningEnumerable<T>`).
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           slotmap_nullcond_call_getowningenumerator_rejected_stdlib_4_21) {
    expectUnimplementedInheritedCallRejected(kSlotMapNullCondOwningCall,
                                              "GetOwningEnumerator",
                                              "IOwningEnumerable<T>");
}

// §26.5 rule 1 / stdlib §5 / §4.12 (v0.363): the SIBLING diagnostic -- the
// bare read of an undeclared name on an `IGrouping` receiver -- must name
// the grouping's INHERITED member too. The grouping's surface is `Key` plus
// the `GetEnumerator` it inherits from `IEnumerable<T>` (stdlib §4.12), so a
// message that enumerates the surface as {`Key`} alone is incomplete -- the
// same incompleteness the issue removed from the closed-surface refusal (the
// review's finding F2). RED before the fix: the message named only `Key`.
// The pinned substring "it declares only `Key`" stays, so the conformance
// corpus's three rows (`l5_0021`, `l5_0022`, `s7_5_0017`) keep matching.
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           igrouping_bare_unknown_member_names_inherited_getenumerator_stdlib_5_4_12) {
    const JitResult r = runAot(kGroupingBareUnknownMember);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "no member `Nope` on `IGrouping<TKey, T>`: it declares only `Key`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "inherits `GetEnumerator` from `IEnumerable<T>` (stdlib \xC2\xA7""4.12)"));
}


// fix #10592 round 4 (review rev-r48-10592, finding R1). §26.5 rule 2 / §7.5 /
// stdlib §6.10 / §2.10 (v0.363): the `?.` CALL spelling of `TaskScope`'s
// INHERITED `DisposeAsync`. The `.` CALL spelling is refused by the call
// layer (it types no direct `DisposeAsync()` on a `TaskScope`), and once fix
// #10592 put the inherited member on the head's surface the `?.` spelling was
// ADMITTED: the local degraded to a ZERO `Task` behind #2434's backstop and the
// programme RAN -- over a borrow, which stdlib §6.10 makes a compile error.
// RED before the fix (the programme compiled). A plausible wrong fix -- leaving
// `TaskScope` out of the table, as round 3 did -- keeps it red.
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           taskscope_nullcond_call_disposeasync_rejected_stdlib_6_10) {
    const JitResult r = runAot(kTaskScopeNullCondCall);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "`DisposeAsync` on `TaskScope` is documented by stdlib "
           "\xC2\xA7""6.10 -- it is inherited from `IAsyncDisposable`"));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "NOT IMPLEMENTED by this compiler (#2457)"));
    BEZEL_EXPECT_FALSE(sawNotOnItClaim(r, "DisposeAsync"));
}

// The BARE `?.` spelling (§27.6), formed over the OWNING `await using var`
// binding and CALLED. RED before the fix: the reference was admitted, degraded
// to a zero function value (#2434), and the call was a SILENT NO-OP (the
// programme printed "before call" / "after call" and exited 0). The receiver is
// the scope's OWNER, not a borrow, so the other plausible wrong fix -- widening
// the §28.6 ownership check's `?.` arm to `DisposeAsync` -- keeps it red.
BEZEL_TEST(sema_builtin_closed_surface_inherited_10592,
           taskscope_bare_nullcond_disposeasync_owner_rejected_stdlib_6_10_27_6) {
    const JitResult r = runAot(kTaskScopeBareNullCondOwner);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "a bare reference to `DisposeAsync` (language spec \xC2\xA7""27.6) "
           "is not yet supported on `TaskScope`"));
    BEZEL_EXPECT_FALSE(sawNotOnItClaim(r, "DisposeAsync"));
}
