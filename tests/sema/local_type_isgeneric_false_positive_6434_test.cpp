// Regression test for #6434: isGeneric inferred from key presence.
//
// THE BUG. resolveNamed's generic-param check used s->names.count(first) — key
// presence only. When a LocalTypeSymbol (e.g. Box) was registered with a
// nullptr value in typeScope.names, count() returned 1, incorrectly marking it
// as a generic parameter. A local type nested inside another local type would
// then receive: "local type references the enclosing generic parameter `Box`"
// — even though the program declares NO generic parameters.
//
// THE FIX. Two parts:
//   1. In resolveNamed: changed from count() to checking for the specific
//      nullptr value that marks generic-param markers.
//   2. In resolveTypeDecl and resolveTypesInStmt: removed the nullptr fallback
//      that registered LocalTypeSymbol names as nullptr markers, which collided
//      with the generic-param sentinel.
//
// PRE-FIX BEHAVIOUR (r30-c1, measured). The r1 probe from the r31-rv-localtype
// review:
//
//   module M; import System;
//   public class Outer
//     public method M(): int
//       record Inner
//         public record Deep
//           public record Box(W: int);
//           public method Get(): Box return new Box(7); end Get;
//         end Deep;
//       end Inner;
//       var d := new Inner.Deep(); return d.Get().W;
//     end M;
//   end Outer;
//
// Declares NO generic parameters. Pre-fix: rejected with
// "local type references the enclosing generic parameter `Box`" — the bug.
//
// POST-FIX BEHAVIOUR. The same program is still rejected (with
// "unresolved type name `Box`"), because local-type-to-local-type resolution
// by bare name is not yet implemented. That is a separate, pre-existing
// defect. This test pins the REMOVED diagnostic as absent.
//
// fix #9825 CLOSED THAT SECOND DEFECT TOO (same root cause), so the program is
// now ADMITTED: `Box` is a §11.6 nested type of `Deep`, and `Deep` is a §11.6
// nested type of the local record `Inner` — the nested type's `TypeSymbol` is
// found now, so `resolveTypeDecl`'s §11.3 registration loop runs for it and
// `Box` is in scope in `Deep`'s own body. The row's expectation is updated
// accordingly (the program now RUNS and reads the nested field), and the
// #6434 subject — the spurious generic-parameter diagnostic — is unchanged.
//
// CITATION. §21.10 v0.334: "A local type may not reference an enclosing
// generic parameter (an enclosing method's or class's `T`) — a compile error
// naming the rule." The bug reported this for a program with no generic
// parameters at all.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"   // runAot — the real bezelc AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The spurious diagnostic #6434 produced before the fix. This phrase must NOT
// appear in the output for a program that declares no generic parameters.
constexpr const char* kSpuriousGenericParamDiagnostic =
    "references the enclosing generic parameter";

// The diagnostic that survived the #6434 fix — a separate, pre-existing defect
// where a type nested inside a type nested inside a local type was not
// resolved by bare name. It is NOT the bug #6434 fixed; it was documented as
// the remaining issue.
//
// fix #9825 CLOSED it: the same root cause (a type nested inside a local type
// was never resolved to its `TypeSymbol`, so `resolveTypeDecl`'s §11.3
// registration loop never ran for it) made `Deep`'s OWN nested type
// unregistered. The name is now resolved, so this diagnostic must be ABSENT
// — and the program is admitted, which is what the row now pins.
constexpr const char* kSurvivingDiagnostic = "unresolved type name";

}  // namespace

// ── The #6434 shape: local type with no enclosing generic parameters ──
//
// The program declares NO generic parameters. Pre-fix: wrongly rejected with
// "local type references the enclosing generic parameter `Box`". Post-fix:
// still rejected, but with "unresolved type name `Box`" instead — a different
// defect that exists independently of #6434.
//
// fix #9825 CLOSED that second defect as well: `Deep` is a type nested inside
// the local record `Inner`, and `Box` is a type nested inside `Deep`. The
// nested type's `TypeSymbol` was never found (a local type never opens a
// `resolveTypeDecl`, so `resolveTypeDecl`'s §11.3 registration loop never ran
// for it), so `Box` was in no scope and the program was rejected with
// "unresolved type name `Box`". The program is now ADMITTED — `Box` is a
// §11.6 nested type of `Deep`, reached by bare name in `Deep`'s own body
// (§2.7 "Through nesting", §11.3) — so the program carries a `Main` and the
// row asserts it RUNS and reads the nested field.
//
// The row keeps #6434's own subject: the spurious generic-parameter
// diagnostic must not appear (it did pre-#6434).
BEZEL_TEST(local_type_isgeneric_false_positive_6434,
           no_generic_param_cannot_be_claimed_as_enclosing_generic) {
    // The r1 probe from the r31-rv-localtype review. No generic parameters.
    // The `Program`/`Main` is what the probe lacked: with it the program is
    // admissible, so the row can assert what the compiler DOES with it.
    const std::string src =
        "module M; import System; "
        "public class Outer "
        "  public method M(): int "
        "    record Inner "
        "      public record Deep "
        "        public record Box(W: int); "
        "        public method Get(): Box return new Box(7); end Get; "
        "      end Deep; "
        "    end Inner; "
        "    var d := new Inner.Deep(); return d.Get().W; "
        "  end M; "
        "end Outer; "
        "public class Program "
        "  public static method Main(): int "
        "    var o := new Outer(); Console.WriteLine(o.M()); return 0; "
        "  end Main; "
        "end Program;";
    auto r = runAot(src);

    // THE BUG IS GONE: the spurious generic-parameter diagnostic must not appear.
    // Pre-fix: this message was present. Post-fix: absent.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kSpuriousGenericParamDiagnostic));

    // AND THE SURVIVOR IS GONE TOO (fix #9825): the nested type's own nested
    // type resolves, so the program is admitted and RUNS.
    BEZEL_EXPECT_FALSE(diagnosticMessageContains(r, kSurvivingDiagnostic));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}
