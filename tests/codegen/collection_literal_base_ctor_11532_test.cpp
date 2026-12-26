// Codegen — #11532 (per §15.4, §15.1, §22.5, §22.7, §22.8 step 1, §22.10,
// v0.377): a COLLECTION LITERAL in an INHERITANCE CLAUSE was an INTERNAL
// ERROR when the base class has an EXPLICIT constructor.
//
// WHAT THE SPEC REQUIRES.
//
// §15.4 (*Collection literals*): "A collection literal has no standalone
// type. It is well-typed only in a context that provides the target type: a
// type annotation, or the parameter type of a method call." — the target
// types it admits are positive and CLOSED: inline arrays `[N]T` (§15.1's
// VALUE type), `Array<T>`, `Set<T>`, `LinkedList<T>`, `Dictionary<K, V>` and
// the rest of the list.
//
// §22.10 (*Primary constructors*): "When a class with a primary constructor
// has a base class, the base call appears in the inheritance clause" — the
// clause's base call is a CALL, and §22.8's construction sequence puts it at
// step 1. §22.7 (*Constructors*) owns the `base(...)` / `this(...)` chains,
// and §22.5 (*Optional parameters and named arguments*) owns the binding of
// an argument to a formal.
//
// So at every one of those positions the literal is CONSTRUCTED AT THE
// FORMAL'S TYPE — the ordinary call-argument path already does that
// (`buildOrderedArgs`); the base-call paths did not.
//
// THE DEFECT. `lowerExpr` returns null for a `CollectionLiteralExpr` (the
// literal names no type of its own), and the base-call paths asked it
// directly. The null then reached the #1386 ICE — the program was REFUSED
// with "internal: lowerExpr returned null for positional base-constructor
// argument — #1386" (the clause's spelling) or "… for base-constructor
// argument" (the `base(...)` / `this(...)` chain's) — for EVERY literal kind
// §15.4 admits (issue #11532; the `base(...)` chain's inline-array form is
// issue #11347).
//
// The fix constructs the literal at the bound formal's type and, for a
// PLAIN (borrowing) formal, keeps the fresh production the CALLER's — an
// unbound owned temporary, released once at scope exit (§37.6, the rule the
// borrow-parameter literal arm of `buildOrderedArgs` follows). An `owned`
// formal takes it (§22.3 / §28.8) and the callee discharges it.
//
// Every row prints a value, so a refused program cannot pass: the oracle is
// the AOT path, and a refusal is not a run. runAotChecked runs the
// generated code under AddressSanitizer WITH LeakSanitizer, so the loop row
// pins that the fix neither leaks nor double-frees the literal.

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

// The issue's literal repro: `class C(i: int): B([i, 1])` over a base with
// an EXPLICIT constructor `constructor(x: Array<int>)`. The base's
// constructor reads the argument's Count, so the derived object reports 2
// per construction and the sum over 50 iterations is 100. Before the fix the
// compiler REFUSED the program with the #1386 internal error.
BEZEL_TEST(codegen_collection_literal_base_ctor_11532,
           inheritance_clause_literal_into_an_explicit_base_constructor) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class B\n"
        "  public N: int;\n"
        "  public constructor(x: Array<int>) N := x.Count; end constructor;\n"
        "  public method V(): int => N;\n"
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
    BEZEL_EXPECT_EQ(out(src), "100\n|exit=0");
}

// The `base(...)` CHAIN into an explicit base constructor — §22.7's
// constructor chaining. The chain's argument is bound to the chained-to
// constructor's formal (§22.5), so the literal is constructed at that
// formal's type. Before the fix this was the #11347 refusal ("internal:
// lowerExpr returned null for base-constructor argument — #1386") for the
// inline-array form and the same for the heap-collection form.
BEZEL_TEST(codegen_collection_literal_base_ctor_11532,
           base_chain_literal_into_an_explicit_base_constructor) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class B\n"
        "  public N: int;\n"
        "  public constructor(x: Array<int>) N := x.Count; end constructor;\n"
        "  public method V(): int => N;\n"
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
    BEZEL_EXPECT_EQ(out(src), "100\n|exit=0");
}

// The `this(...)` CHAIN into a sibling constructor of the declaring class —
// the other spelling of §22.7's constructor chaining, and the one that
// reported the same #1386 internal error.
BEZEL_TEST(codegen_collection_literal_base_ctor_11532,
           this_chain_literal_into_an_explicit_constructor) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class C\n"
        "  public N: int;\n"
        "  public constructor(x: Array<int>) N := x.Count; end constructor;\n"
        "  public constructor(i: int, k: string)\n"
        "    this([i, 1]);\n"
        "  end constructor;\n"
        "  public method V(): int => N;\n"
        "end C;\n"
        "public class Program\n"
        "  static method Run(i: int): int\n"
        "    using var c := new C(i, \"k\");\n"
        "    return c.V();\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do t := t + Run(i); end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(out(src), "100\n|exit=0");
}

// The INLINE-ARRAY target, which is §15.1's VALUE type: the aggregate is
// built IN PLACE and the base's field holds it BY VALUE. This is issue
// #11347's literal repro — before the fix it was refused with the #1386
// internal error, and the base's field read back the zero default.
BEZEL_TEST(codegen_collection_literal_base_ctor_11532,
           inline_array_literal_into_an_explicit_base_constructor) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "public class B0\n"
        "  public A: [2]int;\n"
        "  public constructor(a: [2]int) A := a; end constructor;\n"
        "end B0;\n"
        "public class D0: B0\n"
        "  public constructor(k: int)\n"
        "    base([k, 1]);\n"
        "  end constructor;\n"
        "end D0;\n"
        "public class Program\n"
        "  public static method Main(): int\n"
        "    var c := new D0(1);\n"
        "    Console.WriteLine(c.A[0]);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(out(src), "1\n|exit=0");
}

// EVERY literal kind §15.4 admits, at one explicit base constructor each:
// the heap array, the set, the dictionary and the linked list. Their counts
// are 2, 2, 2 and 3, so the sum over 50 iterations is 450. Before the fix
// each of these programs was REFUSED with the #1386 internal error.
BEZEL_TEST(codegen_collection_literal_base_ctor_11532,
           every_literal_kind_into_an_explicit_base_constructor) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class BA\n"
        "  public N: int;\n"
        "  public constructor(x: Array<int>) N := x.Count; end constructor;\n"
        "end BA;\n"
        "public class BS\n"
        "  public N: int;\n"
        "  public constructor(x: Set<int>) N := x.Count; end constructor;\n"
        "end BS;\n"
        "public class BD\n"
        "  public N: int;\n"
        "  public constructor(x: Dictionary<string, int>) N := x.Count; end constructor;\n"
        "end BD;\n"
        "public class BL\n"
        "  public N: int;\n"
        "  public constructor(x: LinkedList<int>) N := x.Count; end constructor;\n"
        "end BL;\n"
        "public class CA(i: int): BA([i, 1])\n"
        "end CA;\n"
        "public class CS: BS\n"
        "  public constructor(i: int)\n"
        "    base([5, 6]);\n"
        "  end constructor;\n"
        "end CS;\n"
        "public class CD: BD\n"
        "  public constructor(i: int)\n"
        "    base([\"a\": 1, \"b\": 2]);\n"
        "  end constructor;\n"
        "end CD;\n"
        "public class CL: BL\n"
        "  public constructor(i: int)\n"
        "    base([7, 8, 9]);\n"
        "  end constructor;\n"
        "end CL;\n"
        "public class Program\n"
        "  static method Run(i: int): int\n"
        "    using var a := new CA(i);\n"
        "    using var s := new CS(i);\n"
        "    using var d := new CD(i);\n"
        "    using var l := new CL(i);\n"
        "    return a.N + s.N + d.N + l.N;\n"
        "  end Run;\n"
        "  public static method Main(): int\n"
        "    var t := 0;\n"
        "    for var i in 0..<50 do t := t + Run(i); end for;\n"
        "    Console.WriteLine(t);\n"
        "    return 0;\n"
        "  end Main;\n"
        "end Program;\n";
    BEZEL_EXPECT_EQ(out(src), "450\n|exit=0");
}

// The boundary control: 200 constructions through a `base(...)` chain whose
// argument is a heap-collection literal of STRINGS. The literal is a fresh
// owned production (§28.3) passed to a PLAIN formal, so the CALLER keeps
// it and releases it once at scope exit (§37.6) — the loop must neither
// leak nor double-free it. The sanitizer is armed (runAotChecked) and a
// leak fails the row.
BEZEL_TEST(codegen_collection_literal_base_ctor_11532,
           base_chain_string_literal_over_two_hundred_constructions_is_clean) {
    const std::string src =
        "module M;\n"
        "import System;\n"
        "import System.Collections.Generic;\n"
        "public class B\n"
        "  public N: int;\n"
        "  public constructor(x: Array<string>) N := x[0].Length; end constructor;\n"
        "  public method V(): int => N;\n"
        "end B;\n"
        "public class C: B\n"
        "  public constructor(i: int)\n"
        "    base([\"ab\", \"cde\"]);\n"
        "  end constructor;\n"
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
    BEZEL_EXPECT_EQ(out(src), "400\n|exit=0");
}
