// Sema — #10197 / §26.5.1 *Specificity ordering* + §26.4 (v0.361).
//
// §26.5.1: a block's `where` clause must be "satisfied by the arguments
// inferred from the receiver"; it is "an applicability filter, never a ranking
// signal". §26.4: the head's constraints "are decided there as at an
// instantiation site (§14.2 *A type parameter as the type argument*), by the
// parameters' constraints". So when the receiver's inferred argument is a TYPE
// PARAMETER in scope, the clause is satisfied iff the constraints in scope
// establish the bound (directly or through a `where T: U` chain, §14.2); an
// unconstrained `T` does not satisfy `E: INumber<E>`.
//
// MEASURED pre-fix (r30-c1): `H<T>(xs: Array<T>)` with no bound on `T` bound
// the `where E: INumber<E>` block (printed `array-number`); expected
// `enumerable`. Same through `this` inside `extension Array<E>`.
//
// ORACLE. `runAot`; EXACT stdout and exit code.

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAot;

namespace {

void ran(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

std::string blocks() {
    return "module M10197; "
           "import System; "
           "import System.Collections.Generic; "
           "extension Array<E> where E: INumber<E> "
           "  public method Which(): string return \"array-number\"; end Which; "
           "end extension; "
           "extension IEnumerable<E> "
           "  public method Which(): string return \"enumerable\"; end Which; "
           "end extension; ";
}

}  // namespace

// THE ISSUE'S REPRO: the bounded `T` still selects the `where` block, the
// unbounded `T` selects the `IEnumerable` block.
BEZEL_TEST(extension_where_clause_type_param_arg_10197,
           unbounded_type_param_does_not_satisfy_where_clause_spec_26_5_1) {
    JitResult r = runAot(
        blocks() +
        "public class Prog "
        "  public static method G<T>(xs: Array<T>): string "
        "    where T: INumber<T> return xs.Which(); end G; "
        "  public static method H<T>(xs: Array<T>): string "
        "    return xs.Which(); end H; "
        "  public static method Main(): int "
        "    var a: Array<int> := [1]; var b: Array<string> := [\"x\"]; "
        "    Console.WriteLine(G(a)); Console.WriteLine(H(b)); "
        "    return 0; end Main; end Prog;");
    ran(r, "array-number\nenumerable\n");
}

// THE `this` FORM: the receiver's argument is the enclosing extension's own
// (unconstrained) `E`.
BEZEL_TEST(extension_where_clause_type_param_arg_10197,
           this_inside_unconstrained_extension_spec_26_5_1) {
    JitResult r = runAot(
        blocks() +
        "extension Array<E> "
        "  public method Via(): string return this.Which(); end Via; "
        "end extension; "
        "public class Prog "
        "  public static method Main(): int "
        "    var a: Array<int> := [1]; var b: Array<string> := [\"x\"]; "
        "    Console.WriteLine(a.Via()); Console.WriteLine(b.Via()); "
        "    return 0; end Main; end Prog;");
    ran(r, "enumerable\nenumerable\n");
}

// A bound established through a `where T: U` chain (§14.2) satisfies the
// clause; a chain that never reaches the bound does not.
BEZEL_TEST(extension_where_clause_type_param_arg_10197,
           chained_bound_satisfies_where_clause_spec_26_5_1) {
    JitResult r = runAot(
        blocks() +
        "public interface IShow method Show(): int; end IShow; "
        "public class Sh: IShow public method Show(): int => 1; end Sh; "
        "public class Prog "
        "  public static method C<T, U>(xs: Array<T>): string "
        "    where T: U where U: INumber<U> return xs.Which(); end C; "
        "  public static method D<T, U>(xs: Array<T>): string "
        "    where T: U where U: IShow return xs.Which(); end D; "
        "  public static method Main(): int "
        "    var a: Array<int> := [1]; "
        "    Console.WriteLine(C<int, int>(a)); "
        "    var s: Array<Sh> := [new Sh()]; "
        "    Console.WriteLine(D<Sh, Sh>(s)); "
        "    return 0; end Main; end Prog;");
    ran(r, "array-number\nenumerable\n");
}

// fix-forward #10197 (rev-c69 REJECT): §14.2 *Constraints on overrides and
// interface implementations* (v0.361): "An `override` of a generic method, and
// a method implementing a generic interface method ..., inherits the
// overridden or implemented declaration's constraints. Omitting the `where`
// clauses is the recommended spelling and means exactly the inherited set".
// So an override / implementation `T` that omits its clause carries
// `INumber<T>`, and the `where E: INumber<E>` block IS applicable.
// MEASURED on the first fix (bcce3aa4a): h1 / h2 printed `enumerable` (a silent
// switch to the other block), h1b was rejected with `no member `OnlyNum` on
// `Array``; r30-c1 and this fix: `array-number` / `n`.
BEZEL_TEST(extension_where_clause_type_param_arg_10197,
           override_omitting_clause_inherits_bound_spec_14_2) {
    JitResult r = runAot(
        blocks() +
        "public class Base "
        "  public virtual method F<T>(xs: Array<T>): string "
        "    where T: INumber<T> return \"base\"; end F; "
        "end Base; "
        "public class Der: Base "
        "  public override method F<T>(xs: Array<T>): string "
        "    return xs.Which(); end F; "
        "end Der; "
        "public class Prog "
        "  public static method Main(): int "
        "    var a: Array<int> := [1]; "
        "    var d: Der := new Der(); "
        "    Console.WriteLine(d.F(a)); "
        "    return 0; "
        "  end Main; "
        "end Prog;");
    ran(r, "array-number\n");
}

BEZEL_TEST(extension_where_clause_type_param_arg_10197,
           interface_impl_omitting_clause_inherits_bound_spec_14_2) {
    JitResult r = runAot(
        blocks() +
        "public interface IW "
        "  method F<T>(xs: Array<T>): string where T: INumber<T>; "
        "end IW; "
        "public class Impl: IW "
        "  public method F<T>(xs: Array<T>): string "
        "    return xs.Which(); end F; "
        "end Impl; "
        "public class Prog "
        "  public static method Main(): int "
        "    var a: Array<int> := [1]; "
        "    var d: Impl := new Impl(); "
        "    Console.WriteLine(d.F(a)); "
        "    return 0; "
        "  end Main; "
        "end Prog;");
    ran(r, "array-number\n");
}

// h1b: the same inherited bound admits a member ONLY the `where` block
// declares (a legal override body; the first fix rejected it).
BEZEL_TEST(extension_where_clause_type_param_arg_10197,
           override_omitting_clause_reaches_where_only_member_spec_14_2) {
    JitResult r = runAot(
        "module M10197b; "
        "import System; "
        "import System.Collections.Generic; "
        "extension Array<E> where E: INumber<E> "
        "  public method OnlyNum(): string return \"n\"; end OnlyNum; "
        "end extension; "
        "public class Base "
        "  public virtual method F<T>(xs: Array<T>): string "
        "    where T: INumber<T> return \"base\"; end F; "
        "end Base; "
        "public class Der: Base "
        "  public override method F<T>(xs: Array<T>): string "
        "    return xs.OnlyNum(); end F; "
        "end Der; "
        "public class Prog "
        "  public static method Main(): int "
        "    var a: Array<int> := [1]; "
        "    var d: Der := new Der(); "
        "    Console.WriteLine(d.F(a)); "
        "    return 0; "
        "  end Main; "
        "end Prog;");
    ran(r, "n\n");
}
