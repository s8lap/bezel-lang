// fix #10892 / #10893 / #10894 (stdlib §4.19 / spec §3.6 rule 2, v0.376):
// the §4.19 requirement is bound by the DECLARATION that binds the parameter
// the element names — and the chain's next link may be the owner it came from.
//
// These rows pin the repair the review of cbfde4b60 asked for, one row for
// each program that review named as WRONG.
//
// Spec §3.6 rule 2 (v0.363) decides the binding: "a requirement reaches a
// declaration through a substitution the same way: where a user declaration
// forms an instantiation at a type argument that is or contains a type
// parameter in scope — ... a call `Eq<U>(a, b)` in the body of `F<U>` — a
// requirement of that instantiation ... is decided not at that site but at the
// instantiations the declaration's own instantiations form by substitution ...
// `F<R>` at each call where `Eq<R>` would be, THROUGH ANY CHAIN of such
// declarations, the diagnostic landing at the first site whose argument
// decides the requirement and naming the chain."
//
// Two faults, one cause — the chain named the next owner by SPELLING and
// refused to revisit one:
//
//   * a parameter is matched by its NAME, so `H<T>.M<U>` called as
//     `H<int>.M<string>()` inside `O<T>` moved the requirement to O's `T` —
//     a different parameter that happens to have the same name — and refused
//     a program the spec admits;
//   * a link BACK to the owner was dropped, so `F<A, B>` calling `F<B, A>`
//     lost the requirement and admitted a program the spec refuses.
//
// ORACLE: `runAot` (the AOT pipeline). Every rejection row asserts the
// SPECIFIC §4.19 diagnostic BY TEXT (not the mere presence of an error) — a
// rejection for an unrelated reason cannot pass — and a real source location.
// Every admission row asserts the program RUNS and prints the stated value.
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
bool hasFrozenArrayElementRejection(const JitResult& r) {
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("FrozenArray<Dog> requires a sendable value type or "
                           "string; Dog is not eligible") != std::string::npos &&
            d.message.find("4.19") != std::string::npos)
            return true;
    return false;
}

// The review's C1 program: `H<T>`'s member `M<U>` holds
// `FrozenArray<Two<T, U>>`, and the call `h.M<string>()` sits inside `O<T>` —
// whose parameter has the SAME NAME as H's, and is a different parameter.
//
// The element is `Two<int, string>` at `H<int>` — a sendable value type — so
// the program is ADMITTED, and the requirement is decided at `new H<int>()`,
// not at `new O<Dog>()`.
const char* kSameNamedParameterProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public record Two<T, U>(A: T, B: U);\n"
    "public class H<T>\n"
    "  public constructor() end constructor;\n"
    "  public method M<U>(): int\n"
    "    var f: FrozenArray<Two<T, U>>? := null;\n"
    "    return 7;\n"
    "  end M;\n"
    "end H;\n"
    "public class O<T>\n"
    "  public constructor() end constructor;\n"
    "  public method Go(): int\n"
    "    using var h := new H<int>();\n"
    "    return h.M<string>();\n"
    "  end Go;\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var o := new O<Dog>();\n"
    "    Console.WriteLine(o.Go());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same shape with a STATIC member: `H<int>.M<string>()`.
const char* kStaticSameNamedParameterProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public record Two<T, U>(A: T, B: U);\n"
    "public class H<T>\n"
    "  public static method M<U>(): int\n"
    "    var f: FrozenArray<Two<T, U>>? := null;\n"
    "    return 7;\n"
    "  end M;\n"
    "end H;\n"
    "public class O<T>\n"
    "  public constructor() end constructor;\n"
    "  public method Go(): int => H<int>.M<string>();\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var o := new O<Dog>();\n"
    "    Console.WriteLine(o.Go());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The review's C2 program: `F<A, B>` holds `FrozenArray<A>` and calls
// `F<B, A>` — the chain comes BACK to the owner — and the call
// `G.F<int, Dog>(1)` binds B to a class, so the requirement is decided there.
const char* kSwappedChainProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class G\n"
    "  public static method F<A, B>(n: int): int\n"
    "    var f: FrozenArray<A>? := null;\n"
    "    if n > 0 then return G.F<B, A>(n - 1); end;\n"
    "    return n;\n"
    "  end F;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.F<int, Dog>(1));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The same shape, but the chain leaves `F` for a second generic method
// (`K<A>`), whose own requirement reaches the outer call.
const char* kSwappedChainSecondMethodProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class G\n"
    "  public static method F<A, B>(n: int): int\n"
    "    if n > 0 then return G.F<B, A>(n - 1); end;\n"
    "    return G.K<A>();\n"
    "  end F;\n"
    "  public static method K<T>(): int\n"
    "    var f: FrozenArray<T>? := null;\n"
    "    return 3;\n"
    "  end K;\n"
    "end G;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    Console.WriteLine(G.F<int, Dog>(1));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// A generic CLASS holds another generic CLASS with its parameters SWAPPED:
// `H<A, B>` holds `FrozenArray<A>` and a field `H<B, A>`, so the requirement
// reaches the class's own instantiation through the swapped chain.
const char* kSwappedClassFieldProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class H<A, B>\n"
    "  public constructor() end constructor;\n"
    "  public property F: FrozenArray<A>? := null;\n"
    "  public property N: H<B, A>? := null;\n"
    "end H;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var h := new H<int, Dog>();\n"
    "    Console.WriteLine(\"k\");\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The review's C1 program: the parameter the element names is bound by the
// declaration it was WRITTEN under, so the requirement is decided at
// `new H<int>()` — and the program is admitted.
//
// WITHOUT the repair: the program is REFUSED at `new O<Dog>()`, because the
// chain matched O's `T` by NAME.
BEZEL_TEST(frozen_array_element_chain_owner_10892,
           same_named_parameter_admitted_spec_3_6) {
    JitResult r = runAot(kSameNamedParameterProgram);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}

// The same shape with a STATIC member.
//
// WITHOUT the repair: the program is REFUSED.
BEZEL_TEST(frozen_array_element_chain_owner_10892,
           static_member_same_named_parameter_admitted_spec_3_6) {
    JitResult r = runAot(kStaticSameNamedParameterProgram);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "7\n");
}

// The review's C2 program: the chain comes BACK to the owner, and the
// requirement is decided at the call that binds B to a class.
//
// WITHOUT the repair: the program COMPILES and RUNS (the link back to the
// owner was dropped, so the requirement was lost).
BEZEL_TEST(frozen_array_element_chain_owner_10892,
           swapped_chain_rejected_spec_3_6) {
    JitResult r = runAot(kSwappedChainProgram);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The same shape, but the chain leaves `F` for a second generic method.
//
// WITHOUT the repair: the program COMPILES and RUNS.
BEZEL_TEST(frozen_array_element_chain_owner_10892,
           swapped_chain_second_method_rejected_spec_3_6) {
    JitResult r = runAot(kSwappedChainSecondMethodProgram);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// A generic CLASS holds another generic CLASS with its parameters swapped.
//
// WITHOUT the repair: the program COMPILES and RUNS.
BEZEL_TEST(frozen_array_element_chain_owner_10892,
           swapped_class_field_rejected_spec_3_6) {
    JitResult r = runAot(kSwappedClassFieldProgram);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
