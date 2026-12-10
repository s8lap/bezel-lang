// Sema — #10426, §27.6 *Method references*, §14.1 *Instantiation and its site*
// (v0.361).
//
// A §27.6 method REFERENCE over a member of a GENERIC interface (or over a
// bare type parameter bounded by one) formed the ERASED signature: the
// reference's formed type kept the declaring type's own type parameter, so the
// target slot spelled at the instantiation was never matched.
//
// §27.6: "A reference's FORMED TYPE is the callee's own signature read as a
// function type"; §14.1: "an instantiation is the constructed type or
// constructed member obtained by substituting type arguments for its type
// parameters" — so the callee of `ia.Get` over `ia: IA<string>` is the member
// `IA<string>.Get` (declared `Get(v: T): T`), and the reference forms
// `(string) -> string`, not `(T) -> T`.
//
// ORACLE. `runAot`; exact stdout and exit code.
//
// MEASURED pre-fix (base r30-c1): every ADMITTING row below was REJECTED at
// the formation — "the initializer for `f` has a type that is not implicitly
// convertible to the target type (§5.1)" — and the REJECTING row was
// ACCEPTED (the erased `(T) -> T` matched the target `(T) -> T` by spelling).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/sema_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::diagnosticMessageContains;
using bezel::test::failedAtCompileTimeWithRealLocation;
using bezel::test::runAot;

namespace {

void ran(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The generic interface under test, its implementation, and the program that
// forms the reference. `receiver` is the reference's receiver spelling and
// `target` the function type the reference is formed at.
const char* kPreamble =
    "module M10426; "
    "public interface IA<T> "
    "  method Get(v: T): T; "
    "end IA; "
    "public class Impl: IA<string> "
    "  public constructor() end constructor; "
    "  public method Get(v: string): string "
    "    return v + \"!\"; "
    "  end Get; "
    "end Impl; ";

// A receiver-qualified reference over a CONCRETE generic-interface receiver.
std::string ifaceReceiverProg() {
    return std::string(kPreamble) +
           "public class Prog "
           "  static method D(ia: IA<string>): string "
           "    var f: (string) -> string := ia.Get; "
           "    return f(\"x\"); "
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl(); "
           "    Console.WriteLine(D(a)); "
           "  end Main; "
           "end Prog;";
}

// The same reference through a BARE TYPE PARAMETER bounded by the generic
// interface (§14.2: "Inside the generic body, T's surface includes IFoo's
// members" — at the bound's OWN type arguments).
std::string bareParamProg() {
    return std::string(kPreamble) +
           "public class Prog "
           "  static method D<T>(e: T): string where T: IA<string> "
           "    var f: (string) -> string := e.Get; "
           "    return f(\"x\"); "
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl(); "
           "    Console.WriteLine(D<Impl>(a)); "
           "  end Main; "
           "end Prog;";
}

// The bound is an interface that EXTENDS the member's declaring interface, so
// the member is reached through the bound's base chain (§14.2, #5473).
std::string inheritedBoundProg() {
    return std::string(kPreamble) +
           "public interface IB<T>: IA<T> end IB; "
           "public class Impl2: IB<string> "
           "  public constructor() end constructor; "
           "  public method Get(v: string): string "
           "    return v + \"!\"; "
           "  end Get; "
           "end Impl2; "
           "public class Prog "
           "  static method D<T>(e: T): string where T: IB<string> "
           "    var f: (string) -> string := e.Get; "
           "    return f(\"x\"); "
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl2(); "
           "    Console.WriteLine(D<Impl2>(a)); "
           "  end Main; "
           "end Prog;";
}

// The reference formed at the instantiation is `(string) -> string`, so a
// target slot spelled at the ENCLOSING type parameter (`(T) -> T`) does not
// match it: the reference is refused at the formation, as §27.6's formed-type
// rule requires.
//
// MEASURED pre-fix: the base formed the ERASED `(T) -> T`, which matched the
// target `(T) -> T` by SPELLING, so the FORMATION itself was admitted and the
// program was rejected only DOWNSTREAM (at the call and at the return). The
// row is RED on the base because the base's rejection never lands at the
// formation.
std::string wrongTargetProg() {
    return std::string(kPreamble) +
           "public class Prog "
           "  static method D<T>(e: T): string where T: IA<string> "
           "    var f: (T) -> T := e.Get; "
           "    return f(\"x\"); "
           "  end D; "
           "  public static method Main() "
           "    using var a := new Impl(); "
           "    Console.WriteLine(D<Impl>(a)); "
           "  end Main; "
           "end Prog;";
}

}  // namespace

// §27.6 / §14.1: the issue's Repro A — a reference over a GENERIC interface
// receiver forms the INSTANTIATED signature.
BEZEL_TEST(method_ref_generic_interface_10426,
           iface_receiver_forms_instantiated_signature_spec_27_6) {
    ran(runAot(ifaceReceiverProg()), "x!\n");
}

// §27.6 / §14.2: the issue's Repro B — the same reference through a BARE
// TYPE PARAMETER bounded by the generic interface.
BEZEL_TEST(method_ref_generic_interface_10426,
           bare_type_param_receiver_forms_instantiated_signature_spec_27_6) {
    ran(runAot(bareParamProg()), "x!\n");
}

// §14.2 / #5473: the bound EXTENDS the member's declaring interface, so the
// member is reached through the bound's base chain.
BEZEL_TEST(method_ref_generic_interface_10426,
           inherited_interface_bound_forms_instantiated_signature_spec_27_6) {
    ran(runAot(inheritedBoundProg()), "x!\n");
}

// §27.6: the formed type is the signature AT THE INSTANTIATION, so a target
// spelled at the enclosing type parameter is not the reference's type.
//
// MEASURED pre-fix: the base formed the ERASED `(T) -> T`, which matched the
// target `(T) -> T` by spelling, so the formation was ADMITTED and the
// program was rejected only downstream — the base's rejection never lands at
// the formation, so this row is RED on the base.
//
// The needle is the FORMATION diagnostic specifically — the base's cascade
// ("the argument 1 of the function call has a type that is not implicitly
// convertible to the target type") carries the same words and would let the
// row pass for the wrong reason.
BEZEL_TEST(method_ref_generic_interface_10426,
           target_at_enclosing_type_param_is_refused_spec_27_6) {
    auto r = runAot(wrongTargetProg());
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(diagnosticMessageContains(
        r, "the initializer for `f` has a type that is not implicitly "
           "convertible to the target type"));
}
