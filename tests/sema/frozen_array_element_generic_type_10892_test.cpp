// fix #10892 (stdlib §4.19 / spec §3.6 rule 2, v0.376): the §4.19
// `FrozenArray<T>` element restriction was NOT read when the element's
// parameter passed THROUGH a generic TYPE — the parameter was bound by the
// enclosing declaration's own instantiation, and the restriction was never
// checked there.
//
// stdlib §4.19 (v0.361) declares `public class FrozenArray<T>: IEnumerable<T>`
// and states: "`T` is restricted by the compiler to **sendable value types and
// `string`** (a compiler-intrinsic restriction in the `Atomic<T>` style,
// checked at instantiation per language spec §3.6): *'FrozenArray<T> requires
// a sendable value type or string; T is not eligible. For class elements,
// frozen ownership trees are a designed future extension.'*"
//
// Spec §3.6 rule 2 (v0.363) decides WHERE the requirement is checked:
// "a requirement reaches a declaration through a substitution the same way:
// where a user declaration forms an instantiation at a type argument that is
// or contains a type parameter in scope — ... a call `Eq<U>(a, b)` in the body
// of `F<U>` — a requirement of that instantiation ... is decided not at that
// site but at the instantiations the declaration's own instantiations form by
// substitution ... `F<R>` at each call where `Eq<R>` would be, THROUGH ANY
// CHAIN of such declarations, the diagnostic landing at the first site whose
// argument decides the requirement and naming the chain."
//
// So the requirement travels with the parameter, and the rejection lands at
// the OUTER instantiation — the one whose argument decides it.
//
// ORACLE: `runAot` (the AOT pipeline). Every row here is a REJECTION row: the
// program's verdict is a compile-time error, so the rows assert the SPECIFIC
// §4.19 diagnostic BY TEXT (not the mere presence of an error) — a rejection
// for an unrelated reason cannot pass. `failedAtCompileTimeWithRealLocation`
// asserts the diagnostic carries a real source location (not the 0:0
// placeholder a synthetic diagnostic carries).
//
// The MUST-STILL-ADMIT controls (the same shapes over an `int`, a `string`, a
// sendable record and an enum) are green on the base too, so they are NOT
// gtest rows (a green-on-base row pins nothing); they live in the lane's
// corpus-candidates directory with the deciding spec sentence.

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
// `element` is the offending type ARGUMENT the instantiation names (stdlib
// §4.19, v0.377: "In the message, `T` stands for the type argument at the
// instantiation"; fix #10922). The rows below spell the element each of
// their programs forms, so a row pins the ARGUMENT the message names and
// not only the message's shape.
bool hasFrozenArrayElementRejection(const JitResult& r, const char* element) {
    const std::string head = std::string("FrozenArray<") + element +
                             "> requires a sendable value type or string; " +
                             element + " is not eligible";
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find(head) != std::string::npos &&
            d.message.find("4.19") != std::string::npos)
            return true;
    return false;
}

// The issue's LITERAL repro: a generic CLASS passes its own parameter to a
// generic METHOD, and the §4.19 requirement reaches the class's
// instantiation through that substitution.
const char* kClassToGenericMethodRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class G\n"
    "  public static method Freeze<T>(a: Array<T>): owned FrozenArray<T>\n"
    "    return FrozenArray<T>.From(a);\n"
    "  end Freeze;\n"
    "end G;\n"
    "public class H<T>\n"
    "  public constructor() end constructor;\n"
    "  public method Len(a: Array<T>): int\n"
    "    using var z := G.Freeze<T>(a);\n"
    "    return z.Length;\n"
    "  end Len;\n"
    "end H;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    using var h := new H<Dog>();\n"
    "    Console.WriteLine(h.Len(a));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A generic CLASS forms another generic TYPE: the type argument carries the
// class's own parameter, and the requirement travels with it.
const char* kClassFormsGenericTypeRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C<T>\n"
    "  public constructor() end constructor;\n"
    "  public method In(): int\n"
    "    if false then var z: FrozenArray<T>? := null; end;\n"
    "    return 1;\n"
    "  end In;\n"
    "end C;\n"
    "public class O<U>\n"
    "  public constructor() end constructor;\n"
    "  public method Q(): int\n"
    "    using var c := new C<U>();\n"
    "    return c.In();\n"
    "  end Q;\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var o := new O<Dog>();\n"
    "    Console.WriteLine(o.Q());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The CLASS's parameter and the METHOD's parameter TOGETHER: the element
// names both, and the requirement is decided only where both are bound.
const char* kClassAndMethodParamsRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Klass\n"
    "end Klass;\n"
    "public record Two<A, B>(X: A, Y: B);\n"
    "public class C<T>\n"
    "  public static method M<U>()\n"
    "    var a: FrozenArray<Two<T, U>>? := null;\n"
    "    Console.WriteLine(a = null);\n"
    "  end M;\n"
    "end C;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    C<int>.M<Klass>();\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A generic TYPE's own field carries the requirement, and the type is
// instantiated through ANOTHER generic type: the chain is two deep.
const char* kGenericTypeFieldRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class H<T>\n"
    "  public constructor() end constructor;\n"
    "  public property F: FrozenArray<T>? := null;\n"
    "end H;\n"
    "public class O<U>\n"
    "  public constructor() end constructor;\n"
    "  public property H: H<U>? := null;\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var o := new O<Dog>();\n"
    "    Console.WriteLine(o = null);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The chain is THREE deep: the requirement travels `A<V>` -> `B<U>` -> `C<T>`.
const char* kThreeLevelChainRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C<T>\n"
    "  public constructor() end constructor;\n"
    "  public property F: FrozenArray<T>? := null;\n"
    "end C;\n"
    "public class B<U>\n"
    "  public constructor() end constructor;\n"
    "  public property C: C<U>? := null;\n"
    "end B;\n"
    "public class A<V>\n"
    "  public constructor() end constructor;\n"
    "  public property B: B<V>? := null;\n"
    "end A;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new A<Dog>();\n"
    "    Console.WriteLine(a = null);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The issue's literal repro: the requirement reaches the generic CLASS's
// instantiation through the generic METHOD it passes its parameter to, and
// the rejection lands there (§3.6 rule 2's "through any chain of such
// declarations").
//
// WITHOUT the fix: the program compiles, runs and prints 1 — the row fails on
// "no §4.19 diagnostic".
BEZEL_TEST(frozen_array_element_generic_type_10892,
           class_to_generic_method_instantiation_rejected_spec_3_6) {
    JitResult r = runAot(kClassToGenericMethodRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The generic CLASS forms another generic TYPE: the type argument carries the
// class's own parameter, and the requirement travels with it.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_generic_type_10892,
           class_forms_generic_type_instantiation_rejected_spec_3_6) {
    JitResult r = runAot(kClassFormsGenericTypeRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The CLASS's parameter and the METHOD's parameter TOGETHER: the element
// names both, and the requirement is decided only where both are bound.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_generic_type_10892,
           class_and_method_params_instantiation_rejected_spec_3_6) {
    JitResult r = runAot(kClassAndMethodParamsRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Two<int, Klass>"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// A generic TYPE's own FIELD carries the requirement, and the type is
// instantiated through another generic type.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_generic_type_10892,
           generic_type_field_instantiation_rejected_spec_3_6) {
    JitResult r = runAot(kGenericTypeFieldRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The chain is THREE deep: `A<V>` -> `B<U>` -> `C<T>`.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_generic_type_10892,
           three_level_chain_instantiation_rejected_spec_3_6) {
    JitResult r = runAot(kThreeLevelChainRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
