// fix #11382 (§11.6, §13.1, §13.7, v0.377, ruling at #11382): a member's
// EFFECTIVE visibility decides §13.7's signature-type rule.
//
// §13.7: "Every type appearing in a member's signature must be at least as
// visible as the member … a `public` member's signature types must be `public`
// (or more permissive) … a `private` member is unconstrained."
//
// The ruling reads "the member" as the member's EFFECTIVE visibility: "A
// member's effective visibility is the more restrictive of its declared
// visibility and the effective visibility of the type that declares it."
//
// §11.6 already defines that for a nested type — "A nested type's effective
// visibility is the more restrictive of its declared visibility and its
// enclosing class's visibility" — and §13.1 says the same of a member in
// other words: `public` is visible to "anyone who can see the enclosing
// context". So a `public` member of an `internal` class is visible in the
// MODULE only, and an `internal` type in its signature is visible wherever
// the member is.
//
// The case the ruling adds is the `protected` one: "A `public` method of a
// `protected class Inner` in a `public` class can be reached from a derived
// class in another module, so an `internal` type in its signature is an
// error."
//
// Every row below is RED on the base: the base compiled all of them.
//
// `internal` and `protected` stay INCOMPARABLE (§13.1), so neither is "at
// least as visible as" the other: a member that reaches one of them may not
// name a type that reaches only the other. The reach model that answers
// §13.7's question is a set of observers, not a rank, precisely because a
// rank cannot say that of two levels the spec calls incomparable.

#include "support/aot_result_asserts.hpp"  // diagnosticMessageContains, failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"         // runAot
#include "test_harness.hpp"

using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

// A trivial entry point so `runAot` reaches type checking.
constexpr const char* kMain =
    "class Program "
    "  public static method Main() Console.WriteLine(\"x\"); end Main; "
    "end Program; ";

std::string program(const std::string& decls) {
    return "module M; import System; " + decls + kMain;
}

// REJECT: the type in the signature is not visible wherever the member is.
void expectRejected(const std::string& decls, const char* snippet) {
    auto r = runAot(program(decls));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(r, snippet));
}

// ACCEPT: the type in the signature is visible wherever the member is.
void expectAccepted(const std::string& decls) {
    auto r = runAot(program(decls));
    BEZEL_EXPECT_TRUE(r.ran);
}

// The `internal` type every rejected row names.
constexpr const char* kHidden =
    "class Hidden public constructor() end constructor; end Hidden; ";

}  // namespace

// --- the case the ruling adds: a PROTECTED nested class --------------------

BEZEL_TEST(member_signature_effective_visibility_11382,
           protected_nested_class_public_member_internal_type_rejected) {
    // `Inner` is protected in a public class, so a derived class in another
    // module can reach `Inner` — and `Inner`'s public method with it. The
    // `internal` type is not visible there.
    expectRejected(
        std::string(kHidden) +
            "public class Outer "
            "  protected class Inner "
            "    public method M(x: Hidden): int => 1; "
            "  end Inner; "
            "end Outer; ",
        "is less visible than");
}

BEZEL_TEST(member_signature_effective_visibility_11382,
           protected_nested_class_protected_member_internal_type_rejected) {
    // The same class, with a `protected` member: the member's effective
    // visibility is the class's, so the verdict is the same.
    expectRejected(
        std::string(kHidden) +
            "public class Outer "
            "  protected class Inner "
            "    protected method M(x: Hidden): int => 1; "
            "  end Inner; "
            "end Outer; ",
        "is less visible than");
}

// --- `internal` and `protected` are INCOMPARABLE (§13.1) ------------------
//
// A `protected` member is reached by the declaring class and every class
// derived from it — in another module too — so it may not name a type that
// only the module can see. Neither level covers the other, which is why the
// comparison cannot be a rank.

BEZEL_TEST(member_signature_effective_visibility_11382,
           protected_member_of_public_class_internal_type_rejected) {
    expectRejected(
        std::string(kHidden) +
            "public class Outer "
            "  protected method M(x: Hidden): int => 1; "
            "end Outer; ",
        "is less visible than");
}

// --- the base class and the interfaces of a nested class --------------------
//
// §13.7's third bullet: "A class's base class and implemented interfaces must
// be at least as visible as the class." The class's visibility here is its
// EFFECTIVE one (§11.6), so a `public` nested class in a `public` class needs
// a `public` base — and an `internal` one does not. The old walk stopped at
// the module's top-level declarations, so a nested class's base was never
// compared at all.

BEZEL_TEST(member_signature_effective_visibility_11382,
           nested_class_with_internal_base_rejected) {
    expectRejected(
        "class HiddenBase public constructor() end constructor; end HiddenBase; "
        "public class Outer "
        "  public class Inner: HiddenBase "
        "    public constructor() end constructor; "
        "  end Inner; "
        "end Outer; ",
        "is less visible than");
}

BEZEL_TEST(member_signature_effective_visibility_11382,
           protected_nested_class_with_internal_base_rejected) {
    // The same comparison at the `protected` level: a `protected` nested
    // class is reached by a derived class in another module, and an
    // `internal` base is not visible there. `internal` and `protected` are
    // incomparable (§13.1), so the base does not cover the class.
    expectRejected(
        "class HiddenBase public constructor() end constructor; end HiddenBase; "
        "public class Outer "
        "  protected class Inner: HiddenBase "
        "    public constructor() end constructor; "
        "  end Inner; "
        "end Outer; ",
        "is less visible than");
}

// --- CONTROL 1 of 2 ---------------------------------------------------------
//
// The issue's own example: a `public` member of an INTERNAL class naming an
// `internal` type. The member's effective visibility is `internal` — the
// class's — so the `internal` type is visible wherever the member is. This
// row is the one the ruling keeps, and a fix that reduced every member to
// its declared visibility would fail it.

BEZEL_TEST(member_signature_effective_visibility_11382,
           public_member_of_internal_class_internal_type_accepted) {
    expectAccepted(
        "enum Color Red, Green; end Color; "
        "class Car "
        "  public property Color: Color := Color.Red; "
        "end Car; ");
}

// --- CONTROL 2 of 2 ---------------------------------------------------------
//
// The same shape one level down: an `internal` nested class's public member
// naming an `internal` type. The nested class's effective visibility is
// `internal` (§11.6), so the member's is too.

BEZEL_TEST(member_signature_effective_visibility_11382,
           public_member_of_internal_nested_class_internal_type_accepted) {
    expectAccepted(
        std::string(kHidden) +
            "public class Outer "
            "  internal class Inner "
            "    public method M(x: Hidden): int => 1; "
            "  end Inner; "
            "end Outer; ");
}
