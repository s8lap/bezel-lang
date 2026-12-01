// fix #10065 (spec §14.2 *A type parameter as the type argument* and the
// *type-bound constraint* rule, v0.361): a naming whose type argument is a
// NULLABLE open type parameter (`Repo<A, B?>`) satisfied a type bound that the
// concrete `Repo<int, User?>` is refused for.
//
// SPEC BASIS (QUOTED, v0.361 — spec §14.2).
//   "A type-bound constraint — naming a class or interface — implies non-null
//    T"
//   "nullable types `MyClass?` and `IFoo?` are distinct from their
//    non-nullable forms (§7.1) and do not themselves implement the interfaces
//    of their non-nullable counterparts"
//
// THE DEFECT. `Resolver::decideOpenParamTypeBound` (#9209) decides the type
// bound a naming states for an OPEN parameter from the argument PARAMETER's
// own constraints, and never read the `?` on the argument. The bound is
// satisfied by the non-null `B`, but the argument is `B?`, which is a
// distinct type and satisfies no type bound. The plain bound shape
// (`where T: IEntity<int>`, no sibling parameter) is deferred to the
// instantiation-site discharge, which never reads the `?` either.
//
// ROWS (each RED on the base: the base admits the naming, or refuses it with
// the wrong, unsubstituted text).
//   Row 1 — the issue's own repro, `Wrap` instantiated.
//   Row 2 — the same, `Wrap` never instantiated.
//   Row 3 — the plain bound, `where T: IEntity<int>`, `Wrap` instantiated.
// The non-null twins (`Repo<A, B>`, `IBox<B>`) are green on the base and live
// in the conformance corpus.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

const std::string kPrelude =
    "module M;\n"
    "public interface IEntity<K>\n"
    "  readonly property Id: K;\n"
    "end IEntity;\n"
    "public class User(id: int): IEntity<int>\n"
    "  public readonly property Id: int := id;\n"
    "end User;\n";

const std::string kRepo =
    "public class Repo<K, T> where T: IEntity<K>\n"
    "end Repo;\n";

const std::string kMain =
    "public class Program\n"
    "  public static method Main()\n"
    "    Console.WriteLine(\"ok\");\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// Row 1 — the issue's repro verbatim: `Repo<A, B?>` with `Wrap<int, User>`
// instantiated, i.e. `Repo<int, User?>`. The diagnostic states the bound as
// this naming states it (`IEntity<A>`) and lands at the naming (line 11, col 29).
BEZEL_TEST(constraint_open_param_nullable_argument_10065,
           nullable_open_argument_refused_when_wrap_instantiated) {
    auto r = runAot(kPrelude + kRepo +
        "public class Wrap<A, B> where B: IEntity<A>\n"
        "  private _r: Repo<A, B?>?;\n"
        "end Wrap;\n"
        "public class Use\n"
        "  public static method Run()\n"
        "    using var w := new Wrap<int, User>();\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `B?` does not satisfy the constraint "
           "`where T: IEntity<A>` (§14.2)"));
}

// Row 2 — the same declaration, `Wrap` never instantiated: the naming is
// refused at the site all the same.
BEZEL_TEST(constraint_open_param_nullable_argument_10065,
           nullable_open_argument_refused_when_wrap_not_instantiated) {
    auto r = runAot(kPrelude + kRepo +
        "public class Wrap<A, B> where B: IEntity<A>\n"
        "  private _r: Repo<A, B?>?;\n"
        "end Wrap;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `B?` does not satisfy the constraint "
           "`where T: IEntity<A>` (§14.2)"));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, ":11:15: "));
}

// Row 3 — the PLAIN bound (no sibling parameter in it): `IBox<B?>` over
// `where T: IEntity<int>`, with `Wrap<User>` instantiated.
BEZEL_TEST(constraint_open_param_nullable_argument_10065,
           nullable_open_argument_refused_for_plain_bound) {
    auto r = runAot(kPrelude +
        "public interface IBox<T> where T: IEntity<int>\n"
        "end IBox;\n"
        "public class Wrap<B> where B: IEntity<int>\n"
        "  private _b: IBox<B?>?;\n"
        "end Wrap;\n"
        "public class Use\n"
        "  public static method Run()\n"
        "    using var w := new Wrap<User>();\n"
        "  end Run;\n"
        "end Use;\n" + kMain);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "type argument `B?` does not satisfy the constraint "
           "`where T: IEntity<int>` (§14.2)"));
}
