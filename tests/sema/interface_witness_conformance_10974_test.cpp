// fix #10974 (spec §11.2 / §11.8, v0.376): a `static` method does not
// satisfy an INSTANCE interface member, and a static member declaring a
// different number of type parameters of its own does not satisfy a STATIC
// interface member.
//
// THE SPEC.
//
// §11.2 (Interface declaration): "A member matches an interface member when
// it is declared `public`, has the same name, the same arity (parameter
// count), the same number of type parameters of its own (*Generic members*
// below), the same parameter modifiers (`ref`, `out`, `owned`, `scoped`),
// parameter types that are exactly equal under the interface's substitution,
// and a return type that is exactly equal under the interface's substitution
// — and, for a generic method, a constraint set equivalent to the interface
// method's (§14.2)."  The rule closes with: "A mismatch in any position is a
// compile error at the implementing class."
//
// §11.8 (Static interface members): "An interface member may be declared
// `static`: a contract the conforming type — not an instance — must satisfy."
// An INSTANCE interface member is a contract the INSTANCE must satisfy, so a
// `static` method is not its witness; §11.8 applies "the §11.2 matching rule
// … to statics", so §11.2's "the same number of type parameters of its own"
// is part of the STATIC match too.
//
// THE DEFECTS (all measured on the base, staging 5e13d693a, spec v0.376).
//
//  1. A class that declares `public static method Add(item: int)` while
//     listing an interface with `method Add(item: int);` compiled CLEAN. The
//     call through the interface then dispatched a NULL itable slot: a
//     SIGSEGV (exit 139, a jump to address 0). The class's static method
//     made the §12.5 "missing member" report go quiet — the member was
//     "declared" — so nothing refused the class.
//
//  2. The same shape on a RECORD (the record's own conformance path) and on
//     `IComparable<T>` (the issue's own repro) compiled clean.
//
//  3. A `static` witness INHERITED from a base class compiled clean.
//
//  4. A static member declaring a DIFFERENT number of type parameters of its
//     own than the interface's static member satisfied it: `static method
//     Show<X>(x: int)` satisfied `static method Show(x: int)`. §11.2's
//     "the same number of type parameters of its own" is one clause of the
//     matching rule, and it applies to statics (§11.8).
//
// Every row below is RED on the base: the base compiles the program clean
// (`r.ran` is true and no diagnostic is emitted), so `BEZEL_EXPECT_FALSE`
// and the diagnostic needle both fail there.
//
// The rows use the real AOT oracle (`runAot`): the issue's shape is a
// runtime SEGV, so a compile-time refusal is the whole fix.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {
const char* kMain = R"bzl(
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
)bzl";
}  // namespace

// Row 1 — the class shape: a `static` method is not an instance witness.
BEZEL_TEST(sema_interface_witness_conformance_10974,
           static_method_does_not_satisfy_instance_member) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  method Add(item: int);
end IP;
public class L: IP
  public static method Add(item: int) => 0;
end L;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the matching member must be an instance method"));
}

// Row 2 — the record twin (§14.2 rule 2 reads the same matching rule).
BEZEL_TEST(sema_interface_witness_conformance_10974,
           static_method_does_not_satisfy_instance_member_on_a_record) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  method Add(item: int);
end IP;
public record L(x: int): IP
  public static method Add(item: int) => 0;
end L;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the matching member must be an instance method"));
}

// Row 3 — the issue's own repro: `IComparable<T>`'s member is an INSTANCE
// method (§11.2, §11.8), so a `static` CompareTo cannot witness it.
BEZEL_TEST(sema_interface_witness_conformance_10974,
           static_method_does_not_satisfy_comparable_member) {
    auto r = runAot(std::string(R"bzl(module M;
public class It: IComparable<It>
  public N: int;
  public constructor(n: int) N := n; end constructor;
  public static method CompareTo(o: It): int => 77;
end It;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the matching member must be an instance method"));
}

// Row 4 — the witness INHERITED from a base class: a base class's `static`
// method is not the derived class's instance witness either.
BEZEL_TEST(sema_interface_witness_conformance_10974,
           inherited_static_method_does_not_satisfy_instance_member) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  method Add(item: int);
end IP;
public class Base
  public static method Add(item: int) => 0;
end Base;
public class L: Base, IP
end L;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the matching member must be an instance method"));
}

// Row 5 — §11.2's "the same number of type parameters of its own", read on
// the STATIC arm (§11.8 applies §11.2's matching rule to statics).
BEZEL_TEST(sema_interface_witness_conformance_10974,
           static_member_with_a_different_type_parameter_count_does_not_match) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  static method Show(x: int): string;
end IP;
public class L: IP
  public static method Show<X>(x: int): string => "x";
end L;
)bzl") + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "the same number of type parameters of its own"));
}

// CONTROL 1 (at most two per suite): the MUST-STILL-ADMIT twin — an
// INSTANCE method of the same name and arity satisfies the member, and the
// fix must not refuse it. §11.2's matching rule, read whole.
BEZEL_TEST(sema_interface_witness_conformance_10974,
           instance_method_still_satisfies_instance_member) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  method Add(item: int);
end IP;
public class L: IP
  public method Add(item: int) => 0;
end L;
)bzl") + kMain);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "does not implement"));
}

// CONTROL 2 (at most two per suite): the MUST-STILL-ADMIT twin on the
// STATIC arm — a `public static` method of the same signature satisfies a
// STATIC interface member (§11.8).
BEZEL_TEST(sema_interface_witness_conformance_10974,
           public_static_method_still_satisfies_static_member) {
    auto r = runAot(std::string(R"bzl(module M;
public interface IP
  static method Add(item: int);
end IP;
public class L: IP
  public static method Add(item: int) => 0;
end L;
)bzl") + kMain);
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_FALSE(
        bezel::test::diagnosticMessageContains(r, "does not implement"));
}
