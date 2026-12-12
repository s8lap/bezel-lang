// Regression for #10533: §14.2 rule 2's "and DECLARES MATCHING MEMBERS" half
// is not checked at a DECLARATION-LESS built-in interface bound, so
// `record R: IFormattable` with no `ToString(format)` is admitted
// (§14.2, stdlib §2.18, v0.361).
//
// THE RULE
// ========
// spec §14.2 (v0.361) *Interface conformance* (docs/Bezel_Language_Spec.md):
//
//   "2. **T is a record** that lists I (or any interface extending I) in its
//    inheritance clause and declares matching members"
//
//   "4. **T is an enum** that lists I (or any interface extending I) in its
//    inheritance clause and declares the matching public members (§10.5)"
//
// and *Type-parameter bounds*:
//
//   "`where T: IFoo` admits exactly the substitutions for which T conforms to
//    `IFoo` per the rule above."
//
// stdlib §2.18 (v0.361) declares the member the rule means:
//
//   public interface IFormattable
//     method ToString(format: string): string;
//   end IFormattable;
//
// so a record that lists `IFormattable` and declares NO
// `ToString(format: string): string` does NOT conform to `IFormattable`.
//
// THE DEFECT
// ==========
// The DECLARATION-LESS built-in interfaces carry NO synthesized declaration,
// so the §14.2 walk has no interface list to read and both sites DEFER. The
// compiler's own tables then answered the question by the candidate's
// INHERITANCE CLAUSE alone — `sema::declaresBuiltinInterface`
// (src/sema/SymbolCollection.cpp) matches the head name in
// `TypeSymbol::nonSymbolBaseRefs` and never looks at the candidate's MEMBERS.
//
// MEASURED on the base r30-c1 (351a06fdb), with the issue's own repro:
//
//   `Repo<R>` where `record R: IFormattable` (NO member), at
//       `where T: IFormattable`     ACCEPTED (no diagnostic) — WRONG
//   `Repo<R>` where `record R: IFormattable` (WITH `ToString(format)`), at
//       `where T: IFormattable`     ACCEPTED — right
//
// and the consequence the issue names: a generic BODY bounded
// `where T: IFormattable` may then call `x.ToString("F2")` on a candidate that
// has no such member — MEASURED on the base, that call compiles with only a
// codegen WARNING ("codegen cannot dispatch member 'ToString' on receiver of
// type 'T'").
//
// THE FIX
// =======
// The shared §14.2 predicate `candidateConformsToDeclLessBuiltinIface`
// (sema/TypeBoundConformance.hpp; defined in src/sema/TypeResolution_Checks.cpp)
// reads the candidate's MEMBERS as well as its inheritance clause: the
// built-in interfaces' declared member sets are tabulated
// (`kBuiltinIfaceMembers`, src/sema/TypeResolution_Checks.cpp), closed over the
// standard library's own extension edges, and every member must be declared —
// DIRECTLY, because the value kinds are sealed (§9.6, §10.5, §35.8).
//
// THE ROWS
// ========
// Three REJECT rows, each RED on the base (the program compiled with NO
// diagnostic) and GREEN with the fix (the §14.2 diagnostic fires at the
// instantiation site):
//   * the issue's own repro — a RECORD at `IFormattable` (rule 2);
//   * an ENUM at the same head (rule 4 — the enum model of the record);
//   * a RECORD at `IEvent<int>` (stdlib §6.5) — the check is driven by the
//     standard library's own member table, not by one head's spelling.
//
// The ADMITTING TWINS — a record that DOES declare
// `ToString(format: string): string`, a `string` at `IEnumerable<char>`
// (stdlib §9.6) and an `Array<int>` at `IEnumerable<int>` (stdlib §4.4) — are
// GREEN on the base, so they are NOT gtest rows (lane contract §7): they are
// harvested into the conformance corpus from this lane's probe directory
// (`corpus-candidates/`).
//
// Every row's program LOOPS 200 times and prints on each turn, so the
// "the program did not run" assertion is an observation and not a tautology:
// a wrongly-admitted program would print 200 lines.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// True iff some ERROR-severity diagnostic contains `needle`.
bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The §14.2 refusal: the diagnostic fires at the instantiation site, the
// program never runs, and it prints nothing at all.
void expectRefused(const JitResult& r, const std::string& constraint) {
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not satisfy the constraint `" + constraint + "`"));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
}

}  // namespace

// ============================================================================
// #10533's REPRO — the issue's own program, verbatim: a record that lists
// `IFormattable` and declares NO member, at `where T: IFormattable`.
//
// RED on the base (the program compiled with NO diagnostic) and GREEN with the
// fix (the §14.2 diagnostic fires at the instantiation site).
// ============================================================================

// per §14.2 rule 2 and stdlib §2.18 (v0.361), fix #10533
BEZEL_TEST(decl_less_builtin_iface_bound_members_10533,
           record_listing_iformattable_without_member_is_refused_at_iformattable_bound_14_2) {
    auto r = runAot(R"(
module M;
public record R: IFormattable
end R;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<R>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectRefused(r, "where T: IFormattable");
}

// ============================================================================
// The ENUM model of the same rule — §14.2 rule 4: "T is an enum that lists I
// … in its inheritance clause and DECLARES THE MATCHING PUBLIC MEMBERS"
// (§10.5). An enum that lists `IFormattable` and declares no
// `ToString(format: string): string` does not conform to it either.
// ============================================================================

// per §14.2 rule 4, §10.5 and stdlib §2.18 (v0.361), fix #10533
BEZEL_TEST(decl_less_builtin_iface_bound_members_10533,
           enum_listing_iformattable_without_member_is_refused_at_iformattable_bound_14_2) {
    auto r = runAot(R"(
module M;
public enum E: IFormattable
  A, B;
end E;
public class Repo<T> where T: IFormattable
end Repo;
public class Use
  private _r: Repo<E>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectRefused(r, "where T: IFormattable");
}

// ============================================================================
// Another head, to show the check is driven by the standard library's own
// member table and not by one head's spelling: `IEvent<T>` (stdlib §6.5)
// declares `Subscribe(scoped handler: (T) -> ()): owned Subscription`, and a
// record that lists it and declares no `Subscribe` does not conform.
// ============================================================================

// per §14.2 rule 2 and stdlib §6.5 (v0.361), fix #10533
BEZEL_TEST(decl_less_builtin_iface_bound_members_10533,
           record_listing_ievent_without_member_is_refused_at_ievent_bound_14_2) {
    auto r = runAot(R"(
module M;
public record R: IEvent<int>
end R;
public class Repo<T> where T: IEvent<int>
end Repo;
public class Use
  private _r: Repo<R>?;
end Use;
public class Program
  public static method Main()
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
  end Main;
end Program;
)");
    expectRefused(r, "where T: IEvent<int>");
}
