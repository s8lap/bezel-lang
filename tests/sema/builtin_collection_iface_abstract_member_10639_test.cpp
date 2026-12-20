// #10639 (spec §12.5 / §14.2 rule 1 / §23.4 / §26.5 rule 1, stdlib §4.1 /
// §4.2 / §4.12, v0.362): a USER class that lists a BUILT-IN COLLECTION
// interface head in its base list WITHOUT implementing that head's OWN
// members was ACCEPTED.
//
// THE DEFECT (the deferred half of #10541). #10541's fix made the
// ENUMERATION protocol's obligation reach a built-in head's user class — the
// `GetEnumerator` a §4 collection head INHERITS from `IEnumerable<T>`. The
// collection family's OWN members (`IReadOnlyCollection<T>.Count`,
// `IReadOnlyList<T>`'s indexer, `ICollection<T>`'s `IsReadOnly` / `Add` /
// `Clear` / `Contains` / `Remove`, `IList<T>`'s indexer and `Insert`,
// `IOwningCollection<T>`'s and `IOwningList<T>`'s) were NOT collected.
//
// §14.2 rule 1 makes the base list a CONFORMANCE claim ("T is a class that
// lists I (or any interface extending I) in its inheritance clause"), and
// §12.5 makes the interface's member set an OBLIGATION of the conforming
// class — the same obligation a USER interface's member set is. A built-in
// head carries NO user TypeSymbol (`declaration == nullptr`), so it never
// reaches `TypeSymbol::baseTypes` — the list the completeness BFS in
// `Resolver::checkAbstractImplementations` walks — and lands on the deriving
// class's `nonSymbolBaseRefs` instead (the #3139 side list). #10541's fix
// read that list for the enumeration family; the collection family's own
// members were still not collected.
//
// MEASURED on the base (r30-c1): the issue's repro compiles CLEAN (no
// diagnostic at all). With the fix it is refused at the DECLARATION, with
// §12.5's wording.
//
// The rows below are the REJECTION side (each is RED without the fix: on the
// base the program compiles). The ADMITTING side — a class that DOES
// implement every member the head declares — is the boundary control at the
// end (the one check a corpus case cannot express: `assertNoLeak` over a
// 200x loop, with the ASan leg) plus the lane's probe directory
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

}  // namespace

// THE ISSUE'S REPRO, verbatim (issue #10639). `MyL` lists the built-in
// `IList<int>` in its base list and implements NONE of the head's own
// members: stdlib §4.1 declares `Count` (from `IReadOnlyCollection<T>`),
// `IsReadOnly`, the indexer `[i: int]: T`, `Add`, `Clear`, `Contains`,
// `Remove` and `Insert` for `IList<T>`, plus the `GetEnumerator` it inherits
// from `IEnumerable<T>` (§4.12) — so §12.5 refuses the declaration, with the
// same wording the USER interface case gets.
//
// On the base this program COMPILES (no diagnostic at all) and RUNS.
BEZEL_TEST(builtin_collection_iface_abstract_member_10639,
           bad_ilist_missing_own_members_rejected_spec_12_5) {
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
public class MyL: IList<int>
  public method GetEnumerator(): owned IEnumerator<int>
    return new MyEnum();
  end GetEnumerator;
end MyL;
public class Program
  public static method Main(): int
    var l := new MyL();
    var t := 0;
    for var x in l do
      t := t + x;
    end for;
    Console.WriteLine(t);
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `MyL` does not implement inherited abstract member "
           "`Count` (§12.5)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE INDEXER OBLIGATION — the member the completeness check cannot key by
// NAME (§23.4: "An indexer is a property whose name is replaced by
// `[parameters]`"), so it is matched by its index PARAMETER LIST. The class
// below declares every NAMED member stdlib §4.1 declares for `IList<T>` and
// omits ONLY the indexer, so the refusal names the indexer alone.
//
// On the base this program COMPILES (no diagnostic at all).
BEZEL_TEST(builtin_collection_iface_abstract_member_10639,
           bad_ilist_missing_indexer_rejected_spec_12_5) {
    auto r = runAot(R"(
module P;
public class MyL: IList<int>
  public pure property Count: int => 0;
  public property IsReadOnly: bool => false;
  public method Add(item: int) end Add;
  public method Clear() end Clear;
  public method Contains(item: int): bool return false; end Contains;
  public method Remove(item: int): bool return false; end Remove;
  public method Insert(index: int, item: int) end Insert;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Array<int>(0).GetEnumerator();
  end GetEnumerator;
end MyL;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `MyL` does not implement inherited abstract member "
           "`indexer` (§12.5)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE OWNING HEAD — stdlib §4.2's `IOwningCollection<T>`. Its own members
// are `IsReadOnly`, `Add(owned item: T)`, `Clear`, `Contains(item: T)` and
// `Remove(item: T)`, and it inherits `Count` from `IReadOnlyCollection<T>`
// and the `GetEnumerator` from `IEnumerable<T>`. The class below declares
// only the `GetEnumerator`.
//
// On the base this program COMPILES (no diagnostic at all).
BEZEL_TEST(builtin_collection_iface_abstract_member_10639,
           bad_iowningcollection_missing_own_members_rejected_spec_4_2) {
    auto r = runAot(R"(
module P;
public class Cell
  private _n: int;
  public constructor(n: int) _n := n; end constructor;
  public method N(): int return _n; end N;
end Cell;
public class MyL: IOwningCollection<Cell>
  public method GetEnumerator(): owned IEnumerator<Cell>
    return new Array<Cell>(0).GetEnumerator();
  end GetEnumerator;
end MyL;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `MyL` does not implement inherited abstract member "
           "`Count` (§12.5)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE SAME OMISSION AT A GENERIC CLASS — the head's type argument rides the
// class's own type parameter, so the obligation is collected at the class's
// declaration with its own type parameters abstract (§11.2: "The match is
// judged at the implementing type's declaration with its own type parameters
// abstract"). The class below declares every member stdlib §4.1 declares for
// `IList<T>` and omits `Insert`.
//
// On the base this program COMPILES (no diagnostic at all).
BEZEL_TEST(builtin_collection_iface_abstract_member_10639,
           bad_generic_collection_head_missing_insert_rejected) {
    auto r = runAot(R"(
module P;
public class MyL<T>: IList<T>
  public pure property Count: int => 0;
  public property IsReadOnly: bool => false;
  public property [i: int]: T
    get => default(T);
    set => do end;
  end;
  public method Add(item: T) end Add;
  public method Clear() end Clear;
  public method Contains(item: T): bool return false; end Contains;
  public method Remove(item: T): bool return false; end Remove;
  public method GetEnumerator(): owned IEnumerator<T>
    return new Array<T>().GetEnumerator();
  end GetEnumerator;
end MyL;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `MyL` does not implement inherited abstract member "
           "`Insert` (§12.5)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// A CLASS LISTING TWO HEADS — the two heads' member sets are collected
// together, so the refusal names the member the class is missing from
// EITHER of them. The class below lists `IReadOnlyList<int>` (Count, the
// read-only indexer) and `ICollection<int>` (Count, IsReadOnly, Add, Clear,
// Contains, Remove) and omits `Contains`.
//
// On the base this program COMPILES (no diagnostic at all).
BEZEL_TEST(builtin_collection_iface_abstract_member_10639,
           bad_two_heads_missing_contains_rejected_spec_4_1) {
    auto r = runAot(R"(
module P;
public class MyL: IReadOnlyList<int>, ICollection<int>
  public pure property Count: int => 0;
  public property IsReadOnly: bool => false;
  public property [i: int]: int
    get => 0;
    set => do end;
  end;
  public method Add(item: int) end Add;
  public method Clear() end Clear;
  public method Remove(item: int): bool return false; end Remove;
  public method GetEnumerator(): owned IEnumerator<int>
    return new Array<int>(0).GetEnumerator();
  end GetEnumerator;
end MyL;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasErrorContaining(
        r, "concrete class `MyL` does not implement inherited abstract member "
           "`Contains` (§12.5)"));
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_FALSE(r.ran);
}

// THE ADMITTING SIDE — the boundary control. A user class that lists the
// built-in `IList<int>` and DOES declare every member stdlib §4.1 declares
// for that head — `Count`, `IsReadOnly`, the indexer, `Add`, `Clear`,
// `Contains`, `Remove`, `Insert`, and the `GetEnumerator` it inherits from
// `IEnumerable<T>` — so it compiles, RUNS, and is leak-free over a 200x
// loop.
//
// The iteration runs through the INTERFACE view (the `IEnumerable<int>`
// variable), which is the shape the corpus pins for the enumeration family
// (#10541's own boundary control).
//
// This row is GREEN on the base and on the fix; it is the suite's one
// boundary control, and it is the check a corpus case cannot express
// (`assertNoLeak` over a loop, with the ASan leg). It is RED under a
// plausible wrong fix — one that refuses EVERY class that lists a built-in
// collection head, or one that takes the obligation's member set to be the
// head's INHERITED members only (the enumeration family) rather than the
// members the head itself declares.
//
// 200 rounds x (1 + 2 + 3) = 1200; 1200 mod 251 = 196.
BEZEL_TEST(builtin_collection_iface_abstract_member_10639,
           conforming_ilist_admitted_and_leak_free_200x) {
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
public class MyList: IList<int>
  public constructor() end constructor;
  public pure property Count: int => 3;
  public property IsReadOnly: bool => false;
  public property [i: int]: int
    get => 0;
    set => do end;
  end;
  public method Add(item: int) end Add;
  public method Clear() end Clear;
  public method Contains(item: int): bool return false; end Contains;
  public method Remove(item: int): bool return false; end Remove;
  public method Insert(index: int, item: int) end Insert;
  public method GetEnumerator(): owned IEnumerator<int>
    return new MyEnum();
  end GetEnumerator;
end MyList;
public class Program
  public static method Main(): int
    var total := 0;
    for var r in 0..<200 do
      using var l: MyList := new MyList();
      var e: IEnumerable<int> := l;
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
