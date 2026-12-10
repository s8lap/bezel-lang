// Regression tests for issue #10526 — an INTERFACE property's or indexer's
// accessor may carry a BODY, and it was SILENTLY IGNORED (§11.2, Appendix A.4,
// §17.4, v0.361).
//
// THE DEFECT. A.4's `IfaceProperty` / `IfaceIndexer` productions admit the
// accessor-block form, and the interface arm of `Parser::parseInterfaceMember`
// parses it through the CLASS side's shared `parsePropertyAccessor()` — so
// `get => 1;` parsed, and the body was then DROPPED. The program compiled,
// linked, ran, and read the IMPLEMENTING type's value; the interface's own
// body never ran and nothing said so.
//
// THE RULE. §11.2 (spec line 2009, v0.361): "Interface members are implicitly
// public, have no body, and end with `;`." Appendix A.4's `IfaceProperty` /
// `IfaceIndexer` commentary (spec lines 11975-11983, v0.361) says the same
// thing about the accessor form: "in interface context each Accessor uses the
// `;`-terminated AccessorBody (no implementation), enforced semantically. See
// §23.3." — so the GRAMMAR over-admits and the rule is a SEMANTIC one.
// Rationale §17.4: "Interfaces have only signatures" — Bezel has no default
// interface implementations (C# 8+), so there is nothing for an accepted body
// to mean.
//
// WHERE. `Resolver::checkTypeMethodBodies` (src/sema/TypeResolution_Checks.cpp)
// already carries §11.2's "interface member has no body" rule for METHODS
// ("interface method `X` may not have a body (§11.2)"); this fix extends it to
// the interface's PROPERTY / INDEXER accessors, reading each accessor's own
// `ast::PropertyAccessor::bodyKind` (`Expression` | `Block` | `Abstract`) —
// the same raw AST fact the #4110 abstract-property arm reads.
//
// MEASURED on the base (`r30-c1` @ `a8828fafb`): repro 1 and repro 3 compile
// CLEAN (zero diagnostics — `build/bezelc -c`, rc 0), and repro 2 compiles,
// links and RUNS, exiting 42 — the implementing class's value, not the
// interface's own `1`.
//
// ORACLE. Each row asserts the rejection, the diagnostic's own wording, and
// the §11.2 citation. Every row is RED on the base: the programs are admitted
// there and RUN (repros 1 and 3 with the `Main` the issue's `-c` measurement
// did not need), so `failedAtCompileTimeWithRealLocation` is false and the
// wording is absent.
//
// The ADMITTING shapes (the bodyless accessor block `get;` / `set;` /
// `set(owned);`, the auto form `property P: int;`, and the class-side twin
// that carries a real body) are NOT rows here: a spec sentence decides each
// of them, so they belong to the conformance corpus. They are in the lane's
// `probes/corpus-candidates/` directory, each measured green on the base and
// green on this tip.
//
// Cite: spec §11.2 (interface declaration — "Interface members are implicitly
// public, have no body, and end with `;`"), Appendix A.4 `IfaceProperty` /
// `IfaceIndexer` (the accessor block form; the `;`-terminated AccessorBody is
// "enforced semantically"), §23.3 (block-form properties — the accessor block
// and the `set(owned)` spec), §23.4 (indexers — "Indexers may be declared in
// interfaces with the body-less form"), §17.4 (rationale — interfaces have
// only signatures), v0.361. Related: #4110 (the class-side `abstract` member
// whose body could never run — the structural analogue this fix reuses),
// #4101 (the indexer body-presence rule), #10090 (the malformed accessor
// body — the parser-side sibling).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// The diagnostic's own wording — the phrase that names the member kind. The
// interface-METHOD sibling says "interface method `X` may not have a body
// (§11.2)"; this fix reuses that wording for the property and indexer forms,
// so a row pins the whole phrase and not a fragment it shares with anything
// else.
constexpr const char* kPropertyWording = "interface property `P` may not have a body";
constexpr const char* kIndexerWording = "interface indexer may not have a body";

// The §11.2 citation the diagnostic carries.
constexpr const char* kRuleCitation = "§11.2";

bool diagContains(const bezel::test::JitResult& r, const char* sub) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.message.find(sub) != std::string::npos) return true;
    return false;
}

}  // namespace

// =====================================================================
// REJECT — the issue's own three measured repros, plus the two adjacent
// accessor shapes (a SETTER body and a BLOCK body).
// =====================================================================

// REJECT — repro 1: an interface PROPERTY whose getter carries an expression
// body. The issue's program verbatim, plus the `Main` its `-c` measurement did
// not need (on the base this program compiles CLEAN and RUNS — so the row is
// red for the right reason: the program is admitted, not rejected for want of
// an entry point).
BEZEL_TEST(sema_interface_accessor_body_10526,
           interface_property_expression_accessor_body_rejected_spec_11_2) {
    auto r = runAot(
        "module M; "
        "public interface I "
        "  property P: int get => 1; "
        "  end P; "
        "end I; "
        "public class C: I "
        "  public property P: int; "
        "end C; "
        "public class Program "
        "  public static method Main(): int "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kPropertyWording));
    BEZEL_EXPECT_TRUE(diagContains(r, kRuleCitation));
}

// REJECT — repro 2, VERBATIM: the interface's own `get => 1;` beside an
// implementing class whose property returns 42. On the base this program
// compiles, links and runs, EXITING 42 — the implementing class's value, the
// interface's `1` never used and never reported. With the fix the program is
// rejected at the declaration and the read never happens.
BEZEL_TEST(sema_interface_accessor_body_10526,
           interface_property_expression_accessor_body_reads_implementer_rejected_spec_11_2) {
    auto r = runAot(
        "module M; "
        "public interface I "
        "  property P: int get => 1; "
        "  end P; "
        "end I; "
        "public class C: I "
        "  public property P: int => 42; "
        "  public static method Main(): int "
        "    var c := new C(); "
        "    var i: I := c; "
        "    return i.P; "
        "  end Main; "
        "end C;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kPropertyWording));
    BEZEL_EXPECT_TRUE(diagContains(r, kRuleCitation));
}

// REJECT — repro 3: an interface INDEXER whose getter carries an expression
// body. The issue's program verbatim, plus the `Main` its `-c` measurement did
// not need.
BEZEL_TEST(sema_interface_accessor_body_10526,
           interface_indexer_expression_accessor_body_rejected_spec_11_2) {
    auto r = runAot(
        "module M; "
        "public interface I "
        "  property [x: int]: int get => 1; "
        "  end; "
        "end I; "
        "public class Program "
        "  public static method Main(): int "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kIndexerWording));
    BEZEL_EXPECT_TRUE(diagContains(r, kRuleCitation));
}

// REJECT — a SETTER body in an interface property: the sibling accessor arm.
// The rule is per accessor, so the getter is not the only one it reaches.
BEZEL_TEST(sema_interface_accessor_body_10526,
           interface_property_setter_accessor_body_rejected_spec_11_2) {
    auto r = runAot(
        "module M; "
        "public interface I "
        "  property P: int "
        "    get; "
        "    set => 1; "
        "  end P; "
        "end I; "
        "public class Program "
        "  public static method Main(): int "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kPropertyWording));
    BEZEL_EXPECT_TRUE(diagContains(r, kRuleCitation));
}

// REJECT — a BLOCK body in an interface property (`get => do … end;`): the
// second body kind an accessor can carry (`PropertyAccessorBodyKind::Block`),
// so the row exercises the other branch of the accessor scan.
BEZEL_TEST(sema_interface_accessor_body_10526,
           interface_property_block_accessor_body_rejected_spec_11_2) {
    auto r = runAot(
        "module M; "
        "public interface I "
        "  property P: int "
        "    get => do "
        "      var x := 1; "
        "    end; "
        "  end P; "
        "end I; "
        "public class Program "
        "  public static method Main(): int "
        "    return 0; "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagContains(r, kPropertyWording));
    BEZEL_EXPECT_TRUE(diagContains(r, kRuleCitation));
}
