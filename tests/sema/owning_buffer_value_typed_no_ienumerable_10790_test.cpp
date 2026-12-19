// Spec-derived regression test for issue #10790.
//
// §5.1 ("Reference conversions"), §14.2 (*Interface conformance* rule 1),
// §14.1 (*Instantiation and its site*), §14.4 (*`owned` as a generic
// argument*), stdlib §4.14 (`OwningBuffer<T>`, `Span<T>`, `ReadOnlySpan<T>`),
// v0.363.
//
// THE RULE. §5.1's implicit reference conversions are a CLOSED list, and the
// row that reaches an interface is "a type to an interface it implements or
// conforms to". §14.2 rule 1 decides that conformance: "T is a class that
// lists I (or any interface extending I) in its inheritance clause, …".
//
// stdlib §4.14 declares `OwningBuffer<T>` TWICE — once for each of T's two
// categories:
//
//   public class OwningBuffer<T>: IEnumerable<T?>            // class T only
//   public class OwningBuffer<T>                              // no IEnumerable conformance
//   public class OwningBuffer<T>                              // no IEnumerable conformance
//
// and the section says so in prose: "The two presentations are different
// specializations of the same generic class. The compiler resolves T's
// category at instantiation and emits the appropriate slot semantics." The
// `IEnumerable<T?>` conformance therefore belongs to the CLASS-typed
// presentation ALONE.
//
// THE DEFECT. The compiler's own model of the standard library's declaration
// — the §26.5 table (`builtinInterfaceAncestors`, sema/
// BuiltinInterfaceAncestors.hpp) — published `IEnumerable<T?>` for EVERY T, so
// a VALUE-typed buffer (`OwningBuffer<int>`) was ADMITTED at an
// `IEnumerable<int?>` target: a §5.1 conversion the standard library declares
// does not exist.
//
// MEASURED on the base (r30-c1): the program compiled with NO diagnostic and
// then died with an AddressSanitizer heap-buffer-overflow in the enumerator
// (`bz$arrenum$f8$Current`) — the interface view strides NULLABLE slots over
// the value-typed buffer's PLAIN slots, so the walk reads past the end of the
// allocation. The admitted conversion is not merely unsound, it is
// memory-unsafe.
//
// THE FIX. The §26.5 table's `OwningBuffer` row publishes the `IEnumerable<T?>`
// ancestor only for the CLASS-typed presentation; a value-typed element (a
// non-string primitive, or a user record / enum / choice) publishes none, so
// §14.2 rule 1 answers "does not conform" and the §5.1 conversion site
// refuses with the wording the ORDINARY (user-interface) path reports for the
// same class. The split is CONSERVATIVE: an element whose category is not
// DEFINITELY value-typed (a class, an interface, a type parameter, an
// unresolved name) keeps the conformance, so no program the base accepted is
// newly refused on an uncertain read.
//
// THE ROWS. Every refusal row below is RED on the base: the base ADMITS the
// program (no diagnostic at all) and the binary then faults, so `r.ran` is
// true there and the refusal assertions fail. Each row also pins the
// diagnostic's TEXT and a real source location — `failedAtCompileTimeWithRealLocation`
// alone is satisfied by a crash.
//
// THE ONE BOUNDARY CONTROL (the only row that is GREEN on the base) is named
// in the COMMIT BODY, with the plausible WRONG FIX it catches: a fix that
// drops the `OwningBuffer` row's `IEnumerable<T?>` ancestor for EVERY element
// category would refuse the CLASS-typed buffer, which stdlib §4.14 declares
// conforming. It is the suite's leak control (the program runs 200×).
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

// The §5.1 refusal at a conversion whose target is a declaration-less
// built-in interface. The wording is §5.1's own ("not implicitly convertible
// to the target type (§5.1)") — the SAME text the ordinary (user-interface)
// path produces for the same class, so the two paths cannot drift.
void expectRefusedAtTheConversion(const JitResult& r) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    // The RUNTIME shape: the program must NOT run. On the base it ran — and
    // it died with an AddressSanitizer heap-buffer-overflow in the enumerator.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(
        bezel::test::diagnosticMessageContains(r, "not implicitly convertible"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "§5.1"));
}

// The issue's own repro: a VALUE-typed buffer bound to the interface the
// value-typed presentation does NOT declare.
//
// `IEnumerable<int?>` is the head the compiler's own §26.5 table published
// for `OwningBuffer<T>` at EVERY T (the NULLABLE form of the buffer's own
// type parameter, §7.1), so the base's answer for `OwningBuffer<int>` at
// `IEnumerable<int?>` was "conforms".
std::string valueTypedBindingProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var e: IEnumerable<int?> := new OwningBuffer<int>(2);\n"
        "    for var v in e do Console.WriteLine(v); end;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// The ARGUMENT face of the same conversion: a §5.1 parameter of the interface
// type, handed the value-typed buffer.
std::string valueTypedArgumentProgram() {
    return
        "module Conf;\n"
        "public class Program\n"
        "  public static method Walk(xs: IEnumerable<int?>): int\n"
        "    var n := 0;\n"
        "    for var v in xs do n := n + 1; end;\n"
        "    return n;\n"
        "  end Walk;\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<int>(2);\n"
        "    Console.WriteLine(Walk(b));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

// A RECORD element — the other DEFINITELY value-typed category §4.14's
// value-typed presentation admits (besides a primitive). The record is
// declared here so the row reads the DATA the fix handles (the element's
// category), not a constant.
std::string valueTypedRecordBindingProgram() {
    return
        "module Conf;\n"
        "public record Point\n"
        "  public X: int := 0;\n"
        "end Point;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    using var e: IEnumerable<Point?> := new OwningBuffer<Point>(2);\n"
        "    for var v in e do Console.WriteLine(v!.X); end;\n"
        "    Console.WriteLine(\"done\");\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
}

}  // namespace

// THE ISSUE'S REPRO (the initializer face). stdlib §4.14's VALUE-typed
// presentation of `OwningBuffer<T>` lists NO interface, so `OwningBuffer<int>`
// conforms to nothing at `IEnumerable<int?>` and §5.1's row has no subject:
// the binding is a compile error at the initializer.
//
// Before the fix the compiler ADMITTED the program (rc=0, no diagnostic) and
// the binary died with an AddressSanitizer heap-buffer-overflow in the
// enumerator.
BEZEL_TEST(owning_buffer_value_typed_no_ienumerable_10790,
           a_value_typed_owning_buffer_is_refused_at_an_ienumerable_binding) {
    expectRefusedAtTheConversion(runAot(valueTypedBindingProgram()));
}

// THE ARGUMENT FACE of the same conversion — the §5.1 parameter whose type is
// the interface. The base admitted it too, and the argument's own enumerator
// walked the value-typed buffer's plain slots as nullable ones.
BEZEL_TEST(owning_buffer_value_typed_no_ienumerable_10790,
           a_value_typed_owning_buffer_is_refused_at_an_ienumerable_argument) {
    expectRefusedAtTheConversion(runAot(valueTypedArgumentProgram()));
}

// THE OTHER VALUE-TYPED CATEGORY. stdlib §4.14's value-typed presentation
// admits a record element as well as a primitive, so a RECORD-typed buffer
// conforms to nothing either. The row reads the element's own category (a
// user record), so it pins the CATEGORY rule and not just the `int` spelling.
BEZEL_TEST(owning_buffer_value_typed_no_ienumerable_10790,
           a_record_typed_owning_buffer_is_refused_at_an_ienumerable_binding) {
    expectRefusedAtTheConversion(runAot(valueTypedRecordBindingProgram()));
}

// THE ADMITTING TWIN — the suite's boundary control. stdlib §4.14's
// CLASS-typed presentation declares the conformance:
// `public class OwningBuffer<T>: IEnumerable<T?>            // class T only`,
// so `OwningBuffer<Dog>` conforms to `IEnumerable<Dog?>` and must still be
// ADMITTED and RUN.
//
// This row is RED under a plausible WRONG fix — one that drops the row's
// `IEnumerable<T?>` ancestor for EVERY element category (the class-typed
// presentation included) — and it is the suite's leak control: the program
// runs 200× so a leak would show.
BEZEL_TEST(owning_buffer_value_typed_no_ienumerable_10790,
           a_class_typed_owning_buffer_is_still_admitted_and_runs) {
    const std::string program =
        "module Conf;\n"
        "public class Dog\n"
        "  public V: int := 0;\n"
        "  public constructor(v: int) this.V := v; end constructor;\n"
        "end Dog;\n"
        "public class Program\n"
        "  public static method Sum(xs: IEnumerable<Dog?>): int\n"
        "    var s := 0;\n"
        "    for var a in xs do s := s + a!.V; end;\n"
        "    return s;\n"
        "  end Sum;\n"
        "  public static method Main(): int\n"
        "    using var b := new OwningBuffer<Dog>(2, lambda(i: int) => new Dog(i + 3));\n"
        "    var e: IEnumerable<Dog?> := b;\n"
        "    Console.WriteLine(Sum(e));\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    for (int i = 0; i < 200; ++i) {
        const JitResult r = runAot(program);
        BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
        BEZEL_EXPECT_TRUE(r.ran);
        BEZEL_EXPECT_EQ(r.exitCode, 0);
        BEZEL_EXPECT_TRUE(r.stdoutText.find("7") != std::string::npos);
    }
}
