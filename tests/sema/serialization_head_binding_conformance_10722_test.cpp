// Regression tests for issue #10722 — a class that does NOT conform to one of
// the four stdlib §2.14 / §2.15 heads was ADMITTED at a binding whose declared
// type is that head, and the program then SEGFAULTED (exit 139) inside
// `bz_binser_write_string` — a NULL dispatch on a receiver that has no such
// member.
//
// THE SPEC.
//
//   * §5.1 (v0.361) lists the implicit reference conversions; the row that
//     applies here is "a type to an interface it implements or conforms to:
//     classes by declaration or inheritance (§11.2)".
//   * §14.2 rule 1 (v0.361) reads the conformance a class must have: "T is a
//     class that lists I (or any interface extending I) in its inheritance
//     clause, that inherits from a class which conforms to I, or that conforms
//     implicitly".
//   * §11.2 (v0.361) puts the MEMBER half at the implementing class: "A
//     mismatch in any position is a compile error at the implementing class."
//   * stdlib §2.14 (v0.361) declares ISerializer's thirteen members and
//     IDeserializer's fifteen; stdlib §2.15 (v0.361) declares ISerializable
//     and IDeserializable.
//
// THE DEFECT. The four §2.14 / §2.15 heads carry NO user declaration and NO
// TypeSymbol (the compiler mints a declaration for a closed set of built-in
// interfaces only), so the declaration-keyed Named↔Named conversion check
// never saw the pair, and §5.1's row was never ASKED for them: a class
// declaring NONE of the §2.14 members was admitted at an `ISerializer`-typed
// binding — no diagnostic at all — and the program then faulted at the first
// member call.
//
// MEASURED on the base (r30-c1 @ 13c233ffc, bezelc built in this lane's
// worktree): the program COMPILES, rc=0, with NO diagnostic, and the binary
// dies with exit 139 printing nothing (`Console.WriteLine("done")` never
// runs). The same shape was admitted at an argument site, at a return site,
// and through a nullable source, and the `IDeserializer`, `ISerializable` and
// `IDeserializable` heads were admitted too.
//
// THE FIX. The §5.1 conversion check asks the house's §14.2 conformance
// question — `candidateConformsToDeclLessBuiltinIface` (sema/
// TypeBoundConformance.hpp), the SAME predicate the type-naming site and the
// type-argument call site already read (#10467 / #10531 / #10533 / #10659) —
// and refuses the conversion when the source does not conform. A source that
// LISTS the head but does not implement it is left alone: §11.2's obligation is
// the CLASS's own error, and the backend's `checkAgentSurfaceConformance`
// (#10244) reports it AT THE CLASS.
//
// THE ROWS. Every row below is RED on the base: the base ADMITS the program
// and the binary SEGFAULTS, so `ran` is true there and the refusal assertions
// fail. `r.ran == false` IS the runtime shape: the program must never run,
// because running it is what faults. Each row also pins the diagnostic's
// TEXT and a real source location — `failedAtCompileTimeWithRealLocation`
// alone is satisfied by a crash.
//
// The ACCEPTING twins (a conforming class, a derived class, a user interface
// extending the head) are deliberately NOT here: a control a spec sentence
// decides goes to the conformance corpus through the harvest lane, and the
// conforming twin is already the corpus case s11_2_9803.
//
// All rows are on the `runAot` oracle (the in-process JIT harness is
// deprecated).

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

#include <string>

using bezel::test::JitResult;
using bezel::test::runAot;

namespace {

// The §5.1 refusal at a binding whose declared type is one of the four §2.14
// / §2.15 heads. The wording is §5.1's own ("not implicitly convertible to
// the target type (§5.1)") — the SAME text the ordinary (user-interface)
// path produces for the same class, so the two paths cannot drift.
void expectRefusedAtTheBinding(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    // The RUNTIME shape: the program must NOT run. On the base it ran — and
    // it died with exit 139 inside `bz_binser_write_string`.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "not implicitly convertible"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§5.1"));
}

// The §2.14 `ISerializer` surface, member for member (stdlib §2.14) — the
// one shape a conforming class must spell.
constexpr const char* kSerializerSurface =
    "  public method WriteInt(value: long) Console.WriteLine(\"int\"); end WriteInt;\n"
    "  public method WriteUInt(value: ulong) Console.WriteLine(\"uint\"); end WriteUInt;\n"
    "  public method WriteFloat(value: double) Console.WriteLine(\"float\"); end WriteFloat;\n"
    "  public method WriteDecimal(value: decimal) Console.WriteLine(\"dec\"); end WriteDecimal;\n"
    "  public method WriteBool(value: bool) Console.WriteLine(\"bool\"); end WriteBool;\n"
    "  public method WriteString(value: string) Console.WriteLine(\"str:\" + value); end WriteString;\n"
    "  public method WriteChar(value: char) Console.WriteLine(\"char\"); end WriteChar;\n"
    "  public method WriteNull() Console.WriteLine(\"null\"); end WriteNull;\n"
    "  public method BeginObject(fieldCount: int) Console.WriteLine(\"bo\"); end BeginObject;\n"
    "  public method WriteFieldName(name: string) Console.WriteLine(\"fn\"); end WriteFieldName;\n"
    "  public method EndObject() Console.WriteLine(\"eo\"); end EndObject;\n"
    "  public method BeginArray(elementCount: int) Console.WriteLine(\"ba\"); end BeginArray;\n"
    "  public method EndArray() Console.WriteLine(\"ea\"); end EndArray;\n";

// A binding whose declared type is `head`, initialized from a class that
// declares NO member of the head at all.
std::string bindingProgram(const char* head) {
    return std::string("module Conf;\n"
                       "public class Sub\n"
                       "end Sub;\n"
                       "public class Program\n"
                       "  public static method Main(): int\n"
                       "    var s: ") +
           head +
           " := new Sub();\n"
           "    Console.WriteLine(\"done\");\n"
           "    return 0;\n"
           "  end Main;\n"
           "end Program;\n";
}

}  // namespace

// §5.1 + §14.2 rule 1: a class that lists NO interface does not conform to
// `ISerializer`, so the §5.1 reference conversion "a type to an interface it
// implements or conforms to" has no subject, and the binding is a compile
// error at the initializer.
//
// Before the fix the compiler ADMITTED the program (rc=0, no diagnostic) and
// the binary SEGFAULTED (exit 139) at the member call.
BEZEL_TEST(serialization_head_binding_conformance_10722,
           a_class_that_declares_no_member_is_refused_at_an_iserializer_binding) {
    const JitResult r = runAot(
        "module Conf;\n"
        "public class Sub\n"
        "end Sub;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new Sub();\n"
        "    s.WriteString(\"ab\");\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheBinding(r);
}

// The other THREE §2.14 / §2.15 heads: the trigger is the §2.14 DECLARATION
// of the four, so all four refuse the same shape.
BEZEL_TEST(serialization_head_binding_conformance_10722,
           the_other_three_serialization_heads_refuse_the_same_shape) {
    expectRefusedAtTheBinding(runAot(bindingProgram("IDeserializer")));
    expectRefusedAtTheBinding(runAot(bindingProgram("ISerializable")));
    expectRefusedAtTheBinding(runAot(bindingProgram("IDeserializable")));
}

// The same class at the OTHER §5.1 conversion sites — an argument and a
// returned value. §5.1's row is the same row wherever the conversion is
// written, and the base admitted all of them.
BEZEL_TEST(serialization_head_binding_conformance_10722,
           the_same_shape_is_refused_at_an_argument_site_and_a_return_site) {
    expectRefusedAtTheBinding(runAot(
        "module Conf;\n"
        "public class Sub\n"
        "end Sub;\n"
        "public class Program\n"
        "  public static method Take(s: ISerializer): int\n"
        "    s.WriteString(\"ab\");\n"
        "    return 0;\n"
        "  end Take;\n"
        "  public static method Main(): int\n"
        "    Console.WriteLine(Take(new Sub()));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    expectRefusedAtTheBinding(runAot(
        "module Conf;\n"
        "public class Sub\n"
        "end Sub;\n"
        "public class Program\n"
        "  public static method Make(): ISerializer\n"
        "    return new Sub();\n"
        "  end Make;\n"
        "  public static method Main(): int\n"
        "    var s := Make();\n"
        "    s.WriteString(\"ab\");\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
}

// §14.2 rule 1 reads the conformance from the INHERITANCE CLAUSE: a class
// that declares the whole §2.14 surface but does not LIST the head does not
// conform either. The base admitted this shape too, and it SEGFAULTED (exit
// 139) at the member call.
BEZEL_TEST(serialization_head_binding_conformance_10722,
           a_class_that_declares_the_surface_without_listing_the_head_is_refused) {
    const JitResult r = runAot(
        std::string("module Conf;\n"
                    "public class MySer\n") +
        kSerializerSurface +
        "end MySer;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := new MySer();\n"
        "    s.WriteString(\"ab\");\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheBinding(r);
}

// A NULLABLE source at a non-nullable target: the conformance question does
// not depend on the nullability (§14.2's non-nullable rule is a BOUND rule;
// the nullability of a §5.1 conversion is §7's question), so the class that
// does not conform is refused here too — the base admitted it, and the NULL
// receiver faulted.
BEZEL_TEST(serialization_head_binding_conformance_10722,
           a_nullable_source_is_refused_at_an_iserializer_binding) {
    const JitResult r = runAot(
        "module Conf;\n"
        "public class Sub\n"
        "end Sub;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var o: Sub? := new Sub();\n"
        "    var s: ISerializer := o;\n"
        "    s.WriteString(\"ab\");\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n");
    expectRefusedAtTheBinding(r);
}

// §14.2 rule 5 (stdlib §9): a PRIMITIVE conforms exactly to the interfaces
// its own standard-library declaration lists — the comparison pair — so no
// primitive conforms to the §2.14 vocabulary. The base admitted `var s:
// ISerializer := "x";` and the program then SEGFAULTED (exit 139); `var s:
// ISerializer := 5;` compiled into IR the LLVM verifier rejected.
BEZEL_TEST(serialization_head_binding_conformance_10722,
           a_primitive_source_is_refused_at_an_iserializer_binding) {
    expectRefusedAtTheBinding(runAot(
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := \"x\";\n"
        "    s.WriteString(\"ab\");\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
    expectRefusedAtTheBinding(runAot(
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var s: ISerializer := 5;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n"));
}
