// fix #10004 (stdlib §4.19 / spec §3.6 rule 2, v0.363): `FrozenArray<T>`'s
// element-type restriction was NOT read at the instantiations of a generic
// METHOD whose own parameter names the element type, so the instantiation was
// ADMITTED (it compiled and ran) while the concrete and the type-parameter
// spellings were both correctly refused.
//
// stdlib §4.19 (v0.361) declares `public class FrozenArray<T>: IEnumerable<T>`
// and states: "`T` is restricted by the compiler to **sendable value types and
// `string`** (a compiler-intrinsic restriction in the `Atomic<T>` style,
// checked at instantiation per language spec §3.6): *'FrozenArray<T> requires
// a sendable value type or string; T is not eligible. For class elements,
// frozen ownership trees are a designed future extension.'*"
//
// Spec §3.6 rule 2 (v0.363) decides WHERE a generic method's own parameter is
// checked:
//
//   "a use of a generic method's own parameter ... is checked at each
//   instantiation of the method, a call at explicit or inferred type arguments
//   or a method-reference formation at its type arguments (§27.6) among them."
//
// so the diagnostic lands at the CALL, not at the declaration. The same
// sentence's chain clause — "a requirement reaches a declaration through a
// substitution the same way ... `F<R>` at each call where `Eq<R>` would be,
// through any chain of such declarations" — decides that a method passing its
// own parameter down to another generic method carries that method's
// obligation, and the rejection lands at the OUTER call.
//
// ORACLE: `runAot` (the AOT pipeline). Every row here is a REJECTION row: the
// program's verdict is a compile-time error, so the rows assert the SPECIFIC
// §4.19 diagnostic BY TEXT (not the mere presence of an error) — a rejection
// for an unrelated reason cannot pass. `failedAtCompileTimeWithRealLocation`
// asserts the diagnostic carries a real source location (not the 0:0
// placeholder a synthetic diagnostic carries).
//
// The MUST-STILL-ADMIT controls (the same generic method over `Array<int>`,
// and the same chain over `Array<int>`) are green on the base too, so they
// are NOT gtest rows (a green-on-base row pins nothing); they live in the
// lane's corpus-candidates directory with the deciding spec sentence.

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

// The issue's LITERAL repro: a generic METHOD whose own parameter is the
// `FrozenArray<T>` element type, called at an INFERRED type argument that
// binds the parameter to a class element type.
const char* kGenericMethodRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C\n"
    "  public static method Freeze<T>(a: Array<T>): owned FrozenArray<T>\n"
    "    return FrozenArray<T>.From(a);\n"
    "  end Freeze;\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    using var z := C.Freeze(a);\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The BODY spelling: the method's own parameter names the element type only
// in the BODY (`FrozenArray<T>.From(a)`), not in its signature. §3.6 rule 2
// reads the use wherever it is, so the instantiation is refused at the call.
const char* kGenericMethodBodyRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C\n"
    "  public static method Len<T>(a: Array<T>): int\n"
    "    using var z := FrozenArray<T>.From(a);\n"
    "    return z.Length;\n"
    "  end Len;\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    Console.WriteLine(C.Len(a));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The EXPLICIT type-argument spelling: §3.6 rule 2 names "a call at explicit
// or inferred type arguments ... among them", so the explicit spelling is
// refused at the call too.
const char* kGenericMethodExplicitRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C\n"
    "  public static method Freeze<T>(a: Array<T>): owned FrozenArray<T>\n"
    "    return FrozenArray<T>.From(a);\n"
    "  end Freeze;\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    using var z := C.Freeze<Dog>(a);\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The CHAIN spelling: §3.6 rule 2 says a requirement "reaches a declaration
// through a substitution the same way ... `F<R>` at each call where `Eq<R>`
// would be, through any chain of such declarations" — so a generic METHOD
// that passes its own parameter down to another generic METHOD carries that
// method's §4.19 obligation, and the rejection lands at the OUTER call.
const char* kGenericMethodChainRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class G\n"
    "  public static method Inner<T>(a: Array<T>): owned FrozenArray<T>\n"
    "    return FrozenArray<T>.From(a);\n"
    "  end Inner;\n"
    "end G;\n"
    "public class C\n"
    "  public static method Outer<T>(a: Array<T>): int\n"
    "    using var z := G.Inner<T>(a);\n"
    "    return z.Length;\n"
    "  end Outer;\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    Console.WriteLine(C.Outer(a));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

// The METHOD-REFERENCE spelling: §3.6 rule 2 names the formation beside the
// call — "a use of a generic method's own parameter ... is checked at each
// instantiation of the method, a call at explicit or inferred type arguments
// or a method-reference formation at its type arguments (§27.6) among them."
const char* kGenericMethodMethodRefRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class C\n"
    "  public static method Freeze<T>(a: Array<T>): owned FrozenArray<T>\n"
    "    return FrozenArray<T>.From(a);\n"
    "  end Freeze;\n"
    "  public static method Main(): int\n"
    "    var f := C.Freeze<Dog>;\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    using var z := f(a);\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end C;\n";

}  // namespace

// The issue's literal repro: the generic METHOD's instantiation is refused at
// the call with stdlib §4.19's diagnostic.
//
// WITHOUT the fix: the program compiles, runs and prints 1 — the row fails on
// "no §4.19 diagnostic".
BEZEL_TEST(frozen_array_element_generic_method_10004,
           generic_method_instantiation_rejected_spec_3_6) {
    JitResult r = runAot(kGenericMethodRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The BODY spelling: the use of the method's own parameter is in the body,
// and it is refused at the call just the same.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_generic_method_10004,
           generic_method_body_instantiation_rejected_spec_3_6) {
    JitResult r = runAot(kGenericMethodBodyRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The EXPLICIT type-argument spelling: §3.6 rule 2 names it beside the
// inferred one.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_generic_method_10004,
           generic_method_explicit_type_argument_rejected_spec_3_6) {
    JitResult r = runAot(kGenericMethodExplicitRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The CHAIN spelling: the requirement reaches the OUTER method through the
// inner one, so the rejection lands at the outer call (§3.6 rule 2's "through
// any chain of such declarations").
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_generic_method_10004,
           generic_method_chain_instantiation_rejected_spec_3_6) {
    JitResult r = runAot(kGenericMethodChainRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The METHOD-REFERENCE spelling: §3.6 rule 2 names the formation among the
// instantiation sites ("a method-reference formation at its type arguments
// (§27.6)"), so the rejection lands at the FORMATION.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_generic_method_10004,
           generic_method_method_reference_rejected_spec_3_6) {
    JitResult r = runAot(kGenericMethodMethodRefRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
