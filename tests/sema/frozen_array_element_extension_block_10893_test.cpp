// fix #10893 (stdlib §4.19 / spec §3.6 rule 2 / §26.4, v0.376): the §4.19
// `FrozenArray<T>` element restriction was NOT read when the element's
// parameter was bound by a GENERIC EXTENSION BLOCK — §26.4 counts a block's
// parameters, for this rule, as parameters of each of its members, and the
// check happens "at each call of the member at the block arguments the
// receiver binds".
//
// stdlib §4.19 (v0.361) declares `public class FrozenArray<T>: IEnumerable<T>`
// and states: "`T` is restricted by the compiler to **sendable value types and
// `string`** (a compiler-intrinsic restriction in the `Atomic<T>` style,
// checked at instantiation per language spec §3.6): *'FrozenArray<T> requires
// a sendable value type or string; T is not eligible. For class elements,
// frozen ownership trees are a designed future extension.'*"
//
// Spec §26.4 (v0.303) is the rule that makes the extension member's
// parameter a member's own: "a generic extension block's parameters counted,
// for this rule, as parameters of each of its members" and the requirement is
// "checked at each call of the member at the block arguments the receiver
// binds" — the RECEIVER's instantiation of the block's parameter is the type
// argument, and the CALL is the site.
//
// ORACLE: `runAot` (the AOT pipeline). Every row here is a REJECTION row: the
// program's verdict is a compile-time error, so the rows assert the SPECIFIC
// §4.19 diagnostic BY TEXT (not the mere presence of an error) — a rejection
// for an unrelated reason cannot pass. `failedAtCompileTimeWithRealLocation`
// asserts the diagnostic carries a real source location (not the 0:0
// placeholder a synthetic diagnostic carries).
//
// The MUST-STILL-ADMIT controls (the same extension over an `int`, a `string`
// and a sendable record) are green on the base too, so they are NOT gtest
// rows (a green-on-base row pins nothing); they live in the lane's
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

// The issue's LITERAL repro: a generic extension block over `Array<T>`
// declares a member whose element type is the BLOCK's parameter.
const char* kExtensionArrayParamRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "extension Array<T>\n"
    "  method Fz(): owned FrozenArray<T>\n"
    "    return FrozenArray<T>.From(this);\n"
    "  end Fz;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    using var z := a.Fz();\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The extension member calls a GENERIC METHOD with the same requirement:
// the requirement reaches the method through the block's parameter, and the
// rejection lands at the member's call.
const char* kExtensionCallsGenericMethodRepro =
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
    "extension Array<T>\n"
    "  method Fz(): owned FrozenArray<T>\n"
    "    return G.Freeze<T>(this);\n"
    "  end Fz;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    using var z := a.Fz();\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The block's parameter reaches the element through a GENERIC CLASS's
// parameter: the member's own parameter is the enclosing class's.
const char* kExtensionOnGenericClassRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class Box<T>\n"
    "  public constructor() end constructor;\n"
    "  public property V: T? := null;\n"
    "end Box;\n"
    "extension Box<T>\n"
    "  method Fz(): owned FrozenArray<T>\n"
    "    var acc: Array<T> := [];\n"
    "    return FrozenArray<T>.From(acc);\n"
    "  end Fz;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var b := new Box<Dog>();\n"
    "    using var z := b.Fz();\n"
    "    Console.WriteLine(z.Length);\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The extension member carries NO `FrozenArray` spelling of its own: it calls
// a generic method with the block's parameter, so the requirement reaches the
// method THROUGH the block (§3.6 rule 2's chain, §26.4's binding) and the
// rejection lands at the member's call.
const char* kExtensionChainsToGenericMethodRepro =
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
    "extension Array<T>\n"
    "  method Len(): int\n"
    "    using var z := G.Freeze<T>(this);\n"
    "    return z.Length;\n"
    "  end Len;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    Console.WriteLine(a.Len());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The extension member instantiates a GENERIC TYPE with the block's
// parameter: the requirement reaches the constructed type THROUGH the block,
// and the rejection lands at the member's call.
const char* kExtensionInstantiatesGenericTypeRepro =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public class H<T>\n"
    "  public constructor() end constructor;\n"
    "  public property F: FrozenArray<T>? := null;\n"
    "end H;\n"
    "extension Array<T>\n"
    "  method Mk(): int\n"
    "    using var h := new H<T>();\n"
    "    Console.WriteLine(h = null);\n"
    "    return 1;\n"
    "  end Mk;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a: Array<Dog> := [new Dog()];\n"
    "    Console.WriteLine(a.Mk());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

}  // namespace

// The issue's literal repro: the extension member's call is refused with
// stdlib §4.19's diagnostic, because the block's parameter is bound to a
// class element type at that call.
//
// WITHOUT the fix: the program compiles, runs and prints 1 — the row fails
// on "no §4.19 diagnostic".
BEZEL_TEST(frozen_array_element_extension_block_10893,
           extension_array_param_call_rejected_spec_26_4) {
    JitResult r = runAot(kExtensionArrayParamRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The extension member calls a GENERIC METHOD with the same requirement: the
// requirement reaches the method through the block's parameter, and the
// rejection lands at the member's call (§3.6 rule 2's chain, §26.4's
// binding).
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_extension_block_10893,
           extension_member_chain_call_rejected_spec_26_4) {
    JitResult r = runAot(kExtensionCallsGenericMethodRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The extension is over a GENERIC CLASS, and the member's parameter is the
// class's own.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_extension_block_10893,
           extension_on_generic_class_call_rejected_spec_26_4) {
    JitResult r = runAot(kExtensionOnGenericClassRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The extension member carries no `FrozenArray` spelling of its own: the
// requirement reaches the generic METHOD it calls THROUGH the block's
// parameter, so the rejection lands at the member's call.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_extension_block_10893,
           extension_chain_to_generic_method_call_rejected_spec_26_4) {
    JitResult r = runAot(kExtensionChainsToGenericMethodRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The extension member instantiates a GENERIC TYPE with the block's
// parameter: the requirement reaches the constructed type THROUGH the block,
// so the rejection lands at the member's call.
//
// WITHOUT the fix: the program compiles and runs.
BEZEL_TEST(frozen_array_element_extension_block_10893,
           extension_chain_to_generic_type_call_rejected_spec_26_4) {
    JitResult r = runAot(kExtensionInstantiatesGenericTypeRepro);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Dog"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The review's repair row: the extension member's element names the BLOCK's
// parameter and the member's OWN parameter, and the call sits inside `O<T>` —
// whose parameter has the SAME NAME as the block's, and is a different
// parameter.
//
// The element is `Two<int, string>` at the call `a.Xm<string>(null)` on an
// `Array<int>` — a sendable value type — so the program is ADMITTED.
const char* kExtensionMemberSameNamedParameterProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public record Two<T, U>(A: T, B: U);\n"
    "extension Array<T>\n"
    "  public method Xm<U>(u: U?): int\n"
    "    var f: FrozenArray<Two<T, U>>? := null;\n"
    "    return 6;\n"
    "  end Xm;\n"
    "end;\n"
    "public class O<T>\n"
    "  public constructor() end constructor;\n"
    "  public method Go(): int\n"
    "    using var a: Array<int> := [1];\n"
    "    return a.Xm<string>(null);\n"
    "  end Go;\n"
    "end O;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var o := new O<Dog>();\n"
    "    Console.WriteLine(o.Go());\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The member's OWN parameter is bound to a class at the call: the element is
// `Two<int, Dog>` — a record with a class component — so the requirement is
// refused at the member's call (§26.4: "checked at each call of the member at
// the block arguments the receiver binds").
const char* kExtensionMemberClassArgumentProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public record Two<T, U>(A: T, B: U);\n"
    "extension Array<T>\n"
    "  public method Xm<U>(u: U?): int\n"
    "    var f: FrozenArray<Two<T, U>>? := null;\n"
    "    return 6;\n"
    "  end Xm;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a: Array<int> := [1];\n"
    "    Console.WriteLine(a.Xm<Dog>(null));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The RECEIVER binds the block's parameter to a class: the element is
// `Two<Dog, int>` — a record with a class component — so the requirement is
// refused at the member's call, where the receiver binds the block's
// parameters (§26.4).
const char* kExtensionReceiverClassArgumentProgram =
    "module M;\n"
    "import System;\n"
    "import System.Collections;\n"
    "public class Dog\n"
    "end Dog;\n"
    "public record Two<T, U>(A: T, B: U);\n"
    "extension Array<T>\n"
    "  public method Xm<U>(u: U?): int\n"
    "    var f: FrozenArray<Two<T, U>>? := null;\n"
    "    return 6;\n"
    "  end Xm;\n"
    "end;\n"
    "public class Program\n"
    "  public static method Main(): int\n"
    "    using var a := new Array<Dog>();\n"
    "    Console.WriteLine(a.Xm<int>(null));\n"
    "    return 0;\n"
    "  end Main;\n"
    "end Program;\n";

// The extension member's element names the block's parameter, and the call
// sits inside a class whose parameter has the SAME NAME.
//
// WITHOUT the repair: the program is REFUSED at `new O<Dog>()`.
BEZEL_TEST(frozen_array_element_extension_block_10893,
           extension_member_same_named_parameter_admitted_spec_26_4) {
    JitResult r = runAot(kExtensionMemberSameNamedParameterProgram);
    BEZEL_EXPECT_FALSE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "6\n");
}

// The member's OWN parameter is bound to a class at the call.
//
// WITHOUT the repair: the program COMPILES and RUNS.
BEZEL_TEST(frozen_array_element_extension_block_10893,
           extension_member_class_argument_rejected_spec_26_4) {
    JitResult r = runAot(kExtensionMemberClassArgumentProgram);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Two<int, Dog>"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}

// The RECEIVER binds the block's parameter to a class at the member's call.
//
// WITHOUT the repair: the program COMPILES and RUNS.
BEZEL_TEST(frozen_array_element_extension_block_10893,
           extension_receiver_class_argument_rejected_spec_26_4) {
    JitResult r = runAot(kExtensionReceiverClassArgumentProgram);
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    BEZEL_EXPECT_TRUE(hasFrozenArrayElementRejection(r, "Two<Dog, int>"));
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
}
