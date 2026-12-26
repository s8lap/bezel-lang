// Codegen — #11531 (per §15.4, §15.1, §22.5, §22.8 step 0, §22.10, v0.377):
// an INLINE-ARRAY collection literal passed to a base class that has a
// PRIMARY constructor arrived as ZEROS — silently, with no diagnostic.
//
// WHAT THE SPEC REQUIRES.
//
// §15.4 (*Collection literals*): "A collection literal has no standalone
// type. It is well-typed only in a context that provides the target type: a
// type annotation, or the parameter type of a method call." — and the target
// list is positive and CLOSED: "The target types that admit collection
// literals are: Inline arrays `[N]T`, `[N]T?`, `[N owned]T`, `[N owned]T?`
// (the literal must have exactly N elements; …)".
//
// §15.1 (*Inline arrays*): an inline array is a VALUE type — "the aggregate is
// built in place", so it is a target a literal may be constructed at.
//
// §22.10 (*Primary constructors*): "When a class with a primary constructor
// has a base class, the base call appears in the inheritance clause" — and
// §22.8's construction sequence puts the base call at step 1 and the
// primary-constructor parameter capture at step 0, so the base's positional
// slot is filled by the clause's argument.
//
// So a literal at that slot is CONSTRUCTED AT THE SLOT'S TYPE, and the slot
// holds the literal's elements.
//
// THE DEFECT. `lowerExpr` returns null for a `CollectionLiteralExpr` (the
// literal names no type of its own), and the two base-call paths that fill a
// PRIMARY constructor's positional slot — the §22.10 inheritance clause and
// the `base(...)` chain — asked `lowerPositionalSlotLiteral` for the value.
// That helper only knew the HEAP collection targets: it called
// `materializeCollectionLiteralForArg`, which makes a `ptr` to a heap
// collection and DECLINES an inline array, so it returned null for `[N]T`.
// The slot then kept its calloc ZERO: a `[2]int` parameter read back 0
// (issue #11531: `x[0]` printed 0 where 1225 is correct) and a `[2]string`
// one read back a NULL string pointer — a SEGV on `x[1].Length`.
//
// The fix builds the literal at the slot's type, with the aggregate built IN
// PLACE (§15.1), and — for a generic base — at the base's INSTANTIATION
// (§14.1): the slot's own LLVM type is the base's layout at its
// instantiation, not the placeholder reading of an unbound `T`.
//
// Every row prints a value, so a zero-filled slot cannot pass. runAotChecked
// runs the generated code under AddressSanitizer WITH LeakSanitizer; the
// loop row pins that the fix neither leaks nor double-frees.

#include <string>

#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::runAotChecked;

namespace {
std::string out(const std::string& prog) {
    auto r = runAotChecked(prog);
    if (!r.ran) return std::string("<did-not-run>");
    return r.stdoutText + "|exit=" + std::to_string(r.exitCode);
}
}  // namespace

// The issue's literal repro, by the INHERITANCE CLAUSE: `class C(i: int):
// B([i, 1])` over a base with a primary constructor `B(x: [2]int)`. The
// base's slot must hold the literal's elements, so `x[0]` is `i` and the
// sum over 50 iterations is 1225 — the issue's expected value. Before the
// fix the slot kept its calloc zero and the program printed 0.
BEZEL_TEST(codegen_inline_array_literal_base_slot_11531,
           inheritance_clause_literal_fills_the_base_slot) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public class B(x: [2]int)\n"
        "  public method V(): int => x[0];\n"
        "end B;\n"
        "public class C(i: int): B([i, 1])\n"
        "end C;\n"
        "public class Program\n"
        "  static method Run(i: int): int\n"
        "    using var c := new C(i);\n"
        "    return c.V();\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do t := t + Run(i); end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(out(src), "1225\n|exit=0");
}

// The issue's second repro, by the `base(...)` CHAIN into the base's
// primary constructor: `class C: B` with `base([i, 1])`. The chain's
// argument fills the same §22.8 step 0 slot, so the value is 1225 as well.
// Before the fix this one printed 0 too.
BEZEL_TEST(codegen_inline_array_literal_base_slot_11531,
           base_chain_literal_fills_the_base_slot) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public class B(x: [2]int)\n"
        "  public method V(): int => x[0];\n"
        "end B;\n"
        "public class C: B\n"
        "  public constructor(i: int)\n"
        "    base([i, 1]);\n"
        "  end constructor;\n"
        "end C;\n"
        "public class Program\n"
        "  static method Run(i: int): int\n"
        "    using var c := new C(i);\n"
        "    return c.V();\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do t := t + Run(i); end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(out(src), "1225\n|exit=0");
}

// The STRING element, which is where the zero-filled slot was not merely
// wrong but fatal: a `[2]string` slot held a NULL string pointer, so
// `x[1].Length` read through it — a SEGV (the base's run died with a core
// dump before the fix). The literal's second element is three code points
// long, so the sum over 50 iterations is 150.
BEZEL_TEST(codegen_inline_array_literal_base_slot_11531,
           string_element_slot_is_not_a_null_pointer) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public class B(x: [2]string)\n"
        "  public method V(): int => x[1].Length;\n"
        "end B;\n"
        "public class C: B\n"
        "  public constructor(i: int)\n"
        "    base([\"ab\", \"cde\"]);\n"
        "  end constructor;\n"
        "end C;\n"
        "public class Program\n"
        "  static method Run(i: int): int\n"
        "    using var c := new C(i);\n"
        "    return c.V();\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do t := t + Run(i); end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(out(src), "150\n|exit=0");
}

// The GENERIC base, where §14.1 makes the slot's type the base's layout AT
// ITS INSTANTIATION: `class B<T>(x: [2]int)` instantiated at `B<string>`.
// The slot the clause's literal fills is the base's own field, laid out at
// that instantiation — so the aggregate the literal is built in is the
// instantiation's `[2]int` slot and not the erased template's placeholder
// reading. Before the fix the slot held its zero default and the program
// printed 0.
BEZEL_TEST(codegen_inline_array_literal_base_slot_11531,
           generic_base_slot_is_laid_out_at_the_instantiation) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public class B<T>(x: [2]int)\n"
        "  public method V(): int => x[0];\n"
        "end B;\n"
        "public class C(i: int): B<string>([i, 1])\n"
        "end C;\n"
        "public class Program\n"
        "  static method Run(i: int): int\n"
        "    using var c := new C(i);\n"
        "    return c.V();\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do t := t + Run(i); end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(out(src), "1225\n|exit=0");
}

// The boundary control: 200 constructions of a base whose slot holds an
// inline array of STRINGS, read back after the construction. The literal is
// a §15.1 VALUE type (no allocation to release) and the slot's strings are
// the literal's own, so the loop must neither leak nor double-free — the
// sanitizer is armed (runAotChecked) and a leak fails the row.
BEZEL_TEST(codegen_inline_array_literal_base_slot_11531,
           string_slot_over_two_hundred_constructions_is_clean) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public class B(x: [2]string)\n"
        "  public method V(): int => x[1].Length;\n"
        "end B;\n"
        "public class C(i: int): B([\"ab\", \"cde\"])\n"
        "end C;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<200 do\n"
        "      using var c := new C(i);\n"
        "      t := t + c.V();\n"
        "    end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(out(src), "600\n|exit=0");
}
