// fix #10894 (stdlib §4.19 / spec §3.6 rule 2, v0.376): the §4.19
// `FrozenArray<T>` element restriction was NOT read when the element type
// was INFERRED — the bare `FrozenArray.From(a)` form names `FrozenArray<T>`
// with T inferred from the source array's element type, and the inferred T is
// the element type that instantiation names.
//
// stdlib §4.19 (v0.361) declares `public class FrozenArray<T>: IEnumerable<T>`
// and states: "`T` is restricted by the compiler to **sendable value types and
// `string`** (a compiler-intrinsic restriction in the `Atomic<T>` style,
// checked at instantiation per language spec §3.6): *'FrozenArray<T> requires
// a sendable value type or string; T is not eligible. For class elements,
// frozen ownership trees are a designed future extension.'*"
//
// Spec §3.6 rule 2 (v0.363) decides WHERE the requirement is checked: "a use
// of a generic method's own parameter ... is checked at each instantiation of
// the method, a call at explicit or inferred type arguments or a
// method-reference formation at its type arguments (§27.6) among them." The
// INFERRED element is the declaration's own parameter, so the requirement is
// the declaration's, and it is decided at the declaration's instantiations —
// the same place the written-out spelling `FrozenArray<T>.From(a)` puts it.
//
// ORACLE: `runAot` (the AOT pipeline). Every row here is a REJECTION row: the
// program's verdict is a compile-time error, so the rows assert the SPECIFIC
// §4.19 diagnostic BY TEXT (not the mere presence of an error) — a rejection
// for an unrelated reason cannot pass. `failedAtCompileTimeWithRealLocation`
// asserts the diagnostic carries a real source location (not the 0:0
// placeholder a synthetic diagnostic carries).
//
// The MUST-STILL-ADMIT controls (the same body over an `int`, a `string` and
// a sendable record) are green on the base too, so they are NOT gtest rows (a
// green-on-base row pins nothing); they live in the lane's corpus-candidates
// directory with the deciding spec sentence.

#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §4.19 diagnostic, VERBATIM as the stdlib quotes it. Asserted by TEXT,
// so a rejection for an unrelated reason (a wrong arity, an unresolved name,
// a §5.1 conversion failure) cannot pass.
bool hasFrozenArrayElementRejection(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("FrozenArray<Dog> requires a sendable value type or "
                           "string; Dog is not eligible") != std::string::npos &&
            d.message.find("4.19") != std::string::npos)
            return true;
    return false;
}

// The issue's LITERAL repro: the bare `FrozenArray.From(a)` form, whose
// element type is INFERRED from the source array's element type — the
// generic method's own parameter.
const char* kInferredElementRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C\n"
    "  public static method L<T>(a: Array<T>): int\n"
    "    using var z := FrozenArray.From(a);\n"
    "    return z.Length;\n"
    "  end L;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    Console.WriteLine(C.L(a));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same body inside a GENERIC CLASS: the inferred element is the class's
// own parameter, and the requirement is the CONSTRUCTED TYPE's (§3.6 rule 2:
// "A use of a generic type's parameter, in any member body ... is therefore a
// requirement of the constructed type, checked at every site that names it").
const char* kInferredElementInGenericClassRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C<T>\n"
    "  public constructor() end constructor;\n"
    "  public method L(a: Array<T>): int\n"
    "    using var z := FrozenArray.From(a);\n"
    "    return z.Length;\n"
    "  end L;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    using var c := new C<Dog>();\n"
    "    Console.WriteLine(c.L(a));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The inferred element reaches a CLASS element type THROUGH a chain: the
// inferred element is the generic type's own parameter, and the requirement
// travels with it to the outer instantiation.
const char* kInferredElementChainRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C<T>\n"
    "  public constructor() end constructor;\n"
    "  public method L(a: Array<T>): int\n"
    "    using var z := FrozenArray.From(a);\n"
    "    return z.Length;\n"
    "  end L;\n"
    "end C;\n"
    "public class O<U>\n"
    "  public constructor() end constructor;\n"
    "  public method Q(): int\n"
    "    using var c := new C<U>();\n"
    "    return c.L([]);\n"
    "  end Q;\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var o := new O<Dog>();\n"
    "    Console.WriteLine(o.Q());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The issue's literal repro: the bare factory form with an INFERRED element
// is refused at the call, because the inferred element is the generic
// method's own parameter and it is bound to a class element type there.
//
// WITHOUT the fix: the program compiles, runs and prints 1 — the row fails on
// "no §4.19 diagnostic".
BEZEL_TEST(frozen_array_element_inferred_10894,
           inferred_element_call_rejected_spec_3_6) {
    JitResult r = runAot(kInferredElementRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The same body inside a GENERIC CLASS: the requirement is the CONSTRUCTED
// TYPE's, and it is decided at the type's instantiations.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_inferred_10894,
           inferred_element_in_generic_class_rejected_spec_3_6) {
    JitResult r = runAot(kInferredElementInGenericClassRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The inferred element reaches a class element type THROUGH a chain: the
// requirement travels with the type's own parameter to the outer
// instantiation.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_inferred_10894,
           inferred_element_chain_rejected_spec_3_6) {
    JitResult r = runAot(kInferredElementChainRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
