// #10541 (spec §12.5 / §14.2 rule 1 / §26.5 rule 1, stdlib §4.12 / §4.13,
// v0.361): a USER class that declares a BUILT-IN generic interface in its
// base list WITHOUT implementing that interface's member was ACCEPTED, and
// the first call through the interface SEGFAULTed.
//
// THE DEFECT. A built-in interface head carries NO user TypeSymbol
// (`declaration == nullptr`), so it never reaches `TypeSymbol::baseTypes` —
// the list the abstract-member completeness BFS in
// `Resolver::checkAbstractImplementations` walks — and lands on the deriving
// class's `nonSymbolBaseRefs` instead (the #3139 side list, "the only place
// this family lives" — Symbol.hpp). The §12.5 check therefore collected NO
// obligation for a built-in head AT ALL: the same omission that is refused
// against a USER interface — "concrete class `C` does not implement inherited
// abstract member `M` (§12.5)" — was accepted against a built-in one, and
// the accepted program crashed instead of being diagnosed.
//
// MEASURED on the base (r30-c1): the issue's repro compiles clean and
// SEGFAULTs (rc 139) at the first `for`-in. With the fix it is refused at
// the DECLARATION, with §12.5's wording.
//
// The rows below are the REJECTION side (each is RED without the fix: on the
// base the program compiles). The ADMITTING side — a class that DOES
// implement the member, and one that inherits it from a base class — is the
// boundary control at the end (the one check a corpus case cannot express:
// `assertNoLeak` over a 200x loop) plus the lane's probe directory
// (`corpus-candidates/`).
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;
using bezel::test::failedAtCompileTimeWithRealLocation;

namespace {

bool hasErrorContaining(const JitResult& r, const std::string& needle) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(needle) != std::string::npos)
            return true;
    return false;
}

// The concatenated text of every diagnostic — the ASan / LSan report reaches
// the harness inside a diagnostic message.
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
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocs
                  << " allocation(s) / " << leakedBytes
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_TRUE(sawSummary == false);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
}

// The issue's repro, VERBATIM (issue #10541).
const char* kIssueRepro = R"(
module P;
public class Program
  public class Bad: IEnumerable<int>
  end Bad;
  public static method Main()
    using var s: Bad := new Bad();
    var e: IEnumerable<int> := s;
    for var x in e do
      Console.WriteLine(x);
    end for;
  end Main;
end Program;
)";

// A `Main` that does nothing, so a row's verdict is the DECLARATION's and not
// something the body happens to trip over.
const char* kMain = R"(
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)";

}  // namespace

// THE ISSUE'S REPRO (issue #10541), verbatim. `Bad` lists the built-in
// `IEnumerable<int>` in its base list and implements NONE of its members:
// stdlib §4.12 declares `method GetEnumerator(): owned IEnumerator<T>;` for
// that head, so §12.5 refuses the declaration — the same wording the USER
// interface case gets ("does not implement inherited abstract member `M`
// (§12.5)"), and the same verdict the base gave the user-interface twin.
//
// On the base this program COMPILES (no diagnostic at all) and then
// SEGFAULTs (rc 139) at the first `for`-in, because the call through the
// head reaches a `GetEnumerator` the class does not have.
BEZEL_TEST(builtin_iface_abstract_member_10541,
           bad_enumerable_missing_getenumerator_rejected_spec_12_5) {
    auto r = runAot(kIssueRepro);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `Bad` does not implement inherited abstract member "
           "`GetEnumerator` (§12.5)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE SAME OMISSION AT A GENERIC HEAD — the issue's second measured row.
// The class is now reached through a generic method's `IEnumerable<T>`
// parameter, which is the path #8534 opened: the call type-checks (the class
// LISTS the interface, so §14.2 rule 1 admits it) and the SEGV happens
// inside the generic body.
//
// The verdict is still the DECLARATION's: the obligation belongs to the class
// that lists the head, not to the call site, so the refusal lands on the
// class. On the base the program compiles and SIGSEGVs (rc 139).
BEZEL_TEST(builtin_iface_abstract_member_10541,
           missing_getenumerator_through_a_generic_head_rejected) {
    auto r = runAot(R"(
module P;
public class Program
  public class Bad: IEnumerable<int>
  end Bad;
  public static method Count<T>(xs: IEnumerable<T>): int
    var n := 0;
    for var x in xs do
      n := n + 1;
    end for;
    return n;
  end Count;
  public static method Main()
    using var s: Bad := new Bad();
    Console.WriteLine(Count(s));
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `Bad` does not implement inherited abstract member "
           "`GetEnumerator` (§12.5)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE ADMITTING SIDE — the boundary control. The issue's own "Good" row: a
// user class that lists the built-in `IEnumerable<int>` and DOES implement
// the member stdlib §4.12 declares for that head —
// `GetEnumerator` — so it compiles, RUNS, and is leak-free over a 200x loop
// (the enumerator is owned, so each round's `IEnumerator<int>` is
// discharged — §28.3 / §28.10).
//
// This row is GREEN on the base and on the fix; it is the suite's one
// boundary control, and it is the check a corpus case cannot express
// (`assertNoLeak` over a loop, with the ASan leg). It is RED under a
// plausible wrong fix — one that refuses EVERY class that lists a built-in
// interface head, or one that takes the obligation's member set to be the
// head's own members rather than the member the class actually implements.
//
// 200 rounds x (1 + 2 + 3) = 1200; 1200 mod 251 = 196.
BEZEL_TEST(builtin_iface_abstract_member_10541,
           conforming_enumerable_admitted_and_leak_free_200x) {
    auto r = runAotChecked(R"(
module P;
public class MyEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end MyEnum;
public class Program
  public class Good: IEnumerable<int>
    public method GetEnumerator(): owned IEnumerator<int>
      return new MyEnum();
    end GetEnumerator;
  end Good;
  public static method Main(): int
    var total := 0;
    for var r in 0..<200 do
      using var s: Good := new Good();
      var e: IEnumerable<int> := s;
      for var x in e do
        total := total + x;
      end for;
    end for;
    Console.WriteLine(total);
    return total mod 251;
  end Main;
end Program;
)");
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 196);
    BEZEL_EXPECT_EQ(r.stdoutText, "1200\n");
    assertNoLeak(r);
}

// --- THE §11.2 HALF OF THE SAME OBLIGATION, AT THE DECLARATION -------------
//
// The rows above are the OMISSION: the class declares NO member for the head.
// §12.5's completeness set judges a built-in head's member by NAME and ARITY,
// so a class that declares the member with the WRONG SHAPE discharged the
// obligation just as well — and §11.2 asks for more than a name and an arity:
// "A member **matches** an interface member when it is declared `public`, has
// the same name, the same arity (parameter count), …, parameter types that are
// exactly equal under the interface's substitution, and a return type that are
// exactly equal under the interface's substitution", and "A mismatch in any
// position is a compile error at the implementing class" (§11.2, v0.363).
//
// So `GetEnumerator(): int` — where stdlib §4.12 declares
// `GetEnumerator(): owned IEnumerator<T>` — satisfied the obligation, the
// class was CONCRETE, and the call through the head dispatched a function of
// the WRONG return type: the issue's own crash (rc 139), reached through a
// member instead of through an omission.
//
// MEASURED on the base (r30-c1): this program COMPILES (no diagnostic at all)
// and then SEGFAULTS (rc 139) at the first `for`-in. The USER-declared-
// interface twin of the same mistake is refused on the base too (§11.2's own
// diagnostic), and so is the same class at a `where T: IEnumerable<T>` bound
// (fix #10746's member predicate) — this is the DECLARATION-side half.
BEZEL_TEST(builtin_iface_abstract_member_10541,
           wrong_return_type_member_is_refused_at_the_declaration_spec_11_2) {
    auto r = runAot(R"(
module P;
public class Program
  public class Bad: IEnumerable<int>
    public method GetEnumerator(): int
      return 0;
    end GetEnumerator;
  end Bad;
  public static method Main()
    using var s: Bad := new Bad();
    var e: IEnumerable<int> := s;
    for var x in e do
      Console.WriteLine(x);
    end for;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not implement inherited abstract member `GetEnumerator` of "
           "interface `IEnumerable`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// The PUBLICNESS clause of the same match: "A member **matches** an interface
// member when it is declared `public`" (§11.2, v0.363). A `private` member
// is not the interface's member, so it discharges nothing — the same clause
// the §14.2 BOUND walk reads (fix #10717's member predicate) and the same
// clause the USER-declared-interface path enforces at the declaration.
//
// MEASURED on the base (r30-c1): this program COMPILES (no diagnostic at all).
BEZEL_TEST(builtin_iface_abstract_member_10541,
           non_public_member_is_refused_at_the_declaration_spec_11_2) {
    auto r = runAot(R"(
module P;
public class MyEnum: IEnumerator<int>
  private _i: int := 0;
  public constructor() end constructor;
  public method MoveNext(): bool
    _i := _i + 1;
    return _i <= 3;
  end MoveNext;
  public property Current: int => _i;
end MyEnum;
public class Program
  public class Bad: IEnumerable<int>
    private method GetEnumerator(): owned IEnumerator<int>
      return new MyEnum();
    end GetEnumerator;
  end Bad;
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "does not implement inherited abstract member `GetEnumerator` of "
           "interface `IEnumerable`"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}
