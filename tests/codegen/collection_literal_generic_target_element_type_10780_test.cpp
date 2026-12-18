// Regression tests for issue #10780 — a collection literal at a GENERIC user
// sequence-literal target (`class Bag<T>: ICollectionLiteralTarget<Bag<T>, T>`)
// did not convert its elements to the INSTANTIATED element type, and the
// factory was called at the ERASED TEMPLATE.
//
// The non-generic sibling was fixed by #10765 / #10761 (the ONE element
// conversion, `coerceArrayElementToElementType`); at a generic target the
// factory's carrier still named the target's OWN type parameter
// (`ReadOnlyArraySpan<T>`), which — at a literal site outside the generic
// body — was still the PLACEHOLDER `T`:
//
//   * the caller's span was built at the placeholder's width (an i32
//     placeholder → a 4-byte stride) and the elements were stored at their
//     SOURCE width, so `5000000000L` reached the factory as raw bits;
//   * the factory ran as the ERASED template (its `T` an i32 placeholder),
//     so it read the span at the placeholder's width while the caller wrote
//     it at the instantiated width.
//
// MEASURED on the base (r30-c1, `Bag<double> := [5000000000L, 4]`):
// `8.836315602e-314` / `0` — 0x00000004_2A05F200, the element's low 32 bits
// plus the NEXT element's 4 bytes. §15.4.1 (v0.361): each element "must be
// implicitly convertible to" the target's element type, and the lowering
// "emits `C<U>.FromCollectionLiteral(thatSpan)`" — at the target's
// INSTANTIATION.
//
// The fix resolves the target's own type parameters through the target's
// instantiation arguments (§14.1's monomorphization — the same substitution
// the instance-call path installs for `bag.At(0)`), so the element type, the
// element byte size and the factory's own `T` are all the INSTANTIATED ones.
//
// THE CROSS-MODULE GENERIC TARGET IS REFUSED (fix-forward round 2). The
// imported factory is compiled in the DEPENDENCY, at that module's own `int`
// placeholder (§2.8.3 rule 4's cross-module instantiation), and it is not
// exported per instantiation — so there is no importer-side body to
// monomorphize. MEASURED by rev-m46 (FINDING 1): with the imported factory
// recognized, the literal at an imported generic target COMPILED, printed the
// placeholder's `0` where §15.4.1's answer is `5e+09`, and then SEGFAULTED —
// a silent wrong answer plus a crash, on a shape the base REFUSED. So the
// shape is refused with a located diagnostic instead (§14.1 / §2.8.3 rule 4 /
// §2.8.2 clause 2), which is the house's pattern for this family (#2884's
// PROPERTY, #2955 / #10603's INDEXER, #10568's dispatched method).
//
// Cite: spec §15.4.1 (the user-defined sequence-literal protocol), §5.1
// (implicit numeric conversion), §14.1 (monomorphization), §2.5 (dependency
// resolution), §2.8.3 rule 4 (cross-module instantiation), v0.361. Related:
// #10765, #10761, #10620, #2957, #2884, #2955, #10603, #10568.

#include <string>
#include <vector>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::ModuleSource;
using bezel::test::checkedToolchainSkipped;
using bezel::test::runAotChecked;
using bezel::test::runAotModules;

namespace {
void ranAndPrinted(const JitResult& r, const std::string& expected) {
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, expected);
}
}  // namespace

// §15.4.1 / §5.1 / §14.1: the issue's repro — a literal at a GENERIC user
// target whose element type is the INSTANTIATED `double`. Each element must
// be implicitly convertible to it: `5000000000L` → 5000000000.0 and `4` →
// 4.0. FAIL-WITHOUT (base): `8.836315602e-314` / `0` — the raw source bits,
// read at the placeholder's width.
BEZEL_TEST(collection_literal_generic_target_element_type_10780,
           double_element_converts_long_and_int_spec_15_4_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Bag<T>: ICollectionLiteralTarget<Bag<T>, T>
  private owned _items: Array<T>;

  public constructor(capacity: int)
    _items := new Array<T>(capacity);
  end constructor;

  public method Push(item: T) => _items.Add(item);

  public method At(i: int): T => _items[i];

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<T>): owned Bag<T>
    var b := new Bag<T>(elements.Length);
    for var i in 0..<elements.Length do
      b.Push(elements[i]);
    end;
    return b;
  end FromCollectionLiteral;
end Bag;

public class Program
  public static method Main(): int
    using var b: Bag<double> := [5000000000L, 4];
    Console.WriteLine(b.At(0).ToString());
    Console.WriteLine(b.At(1).ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "5e+09\n4\n");
}

// §15.4.1 / §5.1 / §14.1: the same target at `T = long` — an `int` literal
// must widen to the instantiated element type (and the element byte size
// must be the instantiated one, not the placeholder's). FAIL-WITHOUT (base):
// 3028092406290448388 / 0 — the source bits read at the placeholder's width.
BEZEL_TEST(collection_literal_generic_target_element_type_10780,
           long_element_converts_int_spec_15_4_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Bag<T>: ICollectionLiteralTarget<Bag<T>, T>
  private owned _items: Array<T>;

  public constructor(capacity: int)
    _items := new Array<T>(capacity);
  end constructor;

  public method Push(item: T) => _items.Add(item);

  public method At(i: int): T => _items[i];

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<T>): owned Bag<T>
    var b := new Bag<T>(elements.Length);
    for var i in 0..<elements.Length do
      b.Push(elements[i]);
    end;
    return b;
  end FromCollectionLiteral;
end Bag;

public class Program
  public static method Main(): int
    using var b: Bag<long> := [4, 5000000000L];
    Console.WriteLine(b.At(0).ToString());
    Console.WriteLine(b.At(1).ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "4\n5000000000\n");
}

// §15.4.1 / §14.1: a NESTED generic — the target's type ARGUMENT is itself a
// CONSTRUCTED GENERIC type (`Bag<Pair<int, double>>`, a generic record), so
// the element type is a 16-byte value — not the placeholder's 4 — and the
// element byte size must be the instantiated one. FAIL-WITHOUT (base): the
// second field read 0 (the record stored at the placeholder's stride).
BEZEL_TEST(collection_literal_generic_target_element_type_10780,
           nested_generic_argument_spec_15_4_1) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public record Pair<A, B>(First: A, Second: B);

public class Bag<T>: ICollectionLiteralTarget<Bag<T>, T>
  private owned _items: Array<T>;

  public constructor(capacity: int)
    _items := new Array<T>(capacity);
  end constructor;

  public method Push(item: T) => _items.Add(item);

  public method At(i: int): T => _items[i];

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<T>): owned Bag<T>
    var b := new Bag<T>(elements.Length);
    for var i in 0..<elements.Length do
      b.Push(elements[i]);
    end;
    return b;
  end FromCollectionLiteral;
end Bag;

public class Program
  public static method Main(): int
    using var b: Bag<Pair<int, double>> := [new Pair<int, double>(1, 2.5)];
    Console.WriteLine(b.At(0).First.ToString());
    Console.WriteLine(b.At(0).Second.ToString());
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1\n2.5\n");
}

// §15.4.1 / §28.3 / §28.11: the ownership control — a `string` element is
// NOT converted (§5.1 relates no pair with a string), and the element's
// ownership is unchanged: the string literals are fresh producers the
// factory's own `Array<string>` co-owns, and nothing leaks or double-frees
// over 200 iterations under the checked (ASan/LSan) oracle. FAIL-WITHOUT
// (base): the base SEGFAULTs on this shape (the placeholder's 4-byte stride
// against the callee's pointer-sized element).
BEZEL_TEST(collection_literal_generic_target_element_type_10780,
           string_element_unchanged_200x_spec_28_3) {
    const JitResult r = runAotChecked(R"BZ(
module Repro;
public class Bag<T>: ICollectionLiteralTarget<Bag<T>, T>
  private owned _items: Array<T>;

  public constructor(capacity: int)
    _items := new Array<T>(capacity);
  end constructor;

  public method Push(item: T) => _items.Add(item);

  public method At(i: int): T => _items[i];

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<T>): owned Bag<T>
    var b := new Bag<T>(elements.Length);
    for var i in 0..<elements.Length do
      b.Push(elements[i]);
    end;
    return b;
  end FromCollectionLiteral;
end Bag;

public class Program
  public static method Main(): int
    var n: int := 0;
    for var i in 0..<200 do
      using var b: Bag<string> := ["alpha", "beta"];
      n := n + b.At(0).Length + b.At(1).Length;
    end for;
    Console.WriteLine(n);
    return 0;
  end Main;
end Program;
)BZ");
    ranAndPrinted(r, "1800\n");
}

// §2.5 / §15.4.1: the CROSS-MODULE form — the user target is declared in a
// DEPENDENCY module and imported. The imported factory's parameter carries
// no syntactic type (§2.5: there is no AST for a dependency's source), so
// the factory was not recognized at all and the literal fell through to the
// inline-array path (malformed IR: "Invalid indices for GEP pointer type!").
// FAIL-WITHOUT (base): the program does not compile.
//
// The CROSS-MODULE GENERIC form (`BagLib.Bag<double>`) is refused — see the
// row below.
BEZEL_TEST(collection_literal_generic_target_element_type_10780,
           imported_user_target_cross_module_spec_15_4_1) {
    std::vector<ModuleSource> mods;
    mods.push_back({"BagLib", R"BZ(
module BagLib;
public class Bag: ICollectionLiteralTarget<Bag, double>
  private owned _items: Array<double>;

  public constructor(capacity: int)
    _items := new Array<double>(capacity);
  end constructor;

  public method Push(item: double) => _items.Add(item);

  public method At(i: int): double => _items[i];

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<double>): owned Bag
    var b := new Bag(elements.Length);
    for var i in 0..<elements.Length do
      b.Push(elements[i]);
    end;
    return b;
  end FromCollectionLiteral;
end Bag;
)BZ"});
    mods.push_back({"App", R"BZ(
module App;
import BagLib;
public class Program
  public static method Main(): int
    using var b: BagLib.Bag := [5000000000L, 4];
    Console.WriteLine(b.At(0).ToString());
    Console.WriteLine(b.At(1).ToString());
    return 0;
  end Main;
end Program;
)BZ"});
    const JitResult r = runAotModules(mods, "App");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, "5e+09\n4\n");
}

// §14.1 / §2.8.3 rule 4 / §2.8.2 clause 2: the CROSS-MODULE GENERIC target
// is REFUSED with a located diagnostic — it is NOT admitted.
//
// The imported factory is compiled in the DEPENDENCY, at that module's own
// `int` placeholder, and it is not exported per instantiation, so there is no
// importer-side body to monomorphize at `Bag<double>`. MEASURED by rev-m46
// (FINDING 1, on this lane's first attempt): with the imported factory
// recognized, this program COMPILED, printed the placeholder's `0` where
// §15.4.1's answer is `5e+09`, and then SEGFAULTED (ASan: `SEGV on unknown
// address 0x10 in main`) — a silent wrong answer plus a crash. The base
// REFUSED the shape (a malformed-IR abort, with no diagnostic).
//
// So the shape is refused, with the house's located-refusal diagnostic for
// this family (§14.1 / §2.8.3 rule 4 / §2.8.2 clause 2 — the same pattern as
// #2884's PROPERTY, #2955 / #10603's INDEXER and #10568's dispatched
// method), and the program is never admitted.
//
// FAIL-WITHOUT (the src change reverted): the compile fails with the RAW
// verifier report ("Invalid indices for GEP pointer type!" / "IR
// verification failed") and NO diagnostic names the shape — so this row is
// RED without the fix.
BEZEL_TEST(collection_literal_generic_target_element_type_10780,
           imported_generic_target_cross_module_refused_spec_15_4_1) {
    std::vector<ModuleSource> mods;
    mods.push_back({"BagLib", R"BZ(
module BagLib;
public class Bag<T>: ICollectionLiteralTarget<Bag<T>, T>
  private _v: T;

  public constructor(v: T)
    _v := v;
  end constructor;

  public method At(i: int): T => _v;

  public static method FromCollectionLiteral(elements: ReadOnlyArraySpan<T>): owned Bag<T>
    var b := new Bag<T>(elements[0]);
    return b;
  end FromCollectionLiteral;
end Bag;
)BZ"});
    mods.push_back({"App", R"BZ(
module App;
import BagLib;
public class Program
  public static method Main(): int
    using var b: BagLib.Bag<double> := [5000000000L, 4];
    Console.WriteLine(b.At(0).ToString());
    return 0;
  end Main;
end Program;
)BZ"});
    const JitResult r = runAotModules(mods, "App");
    BEZEL_EXPECT_FALSE(checkedToolchainSkipped(r));
    // The program is NOT admitted: it does not run, and it prints nothing.
    BEZEL_EXPECT_FALSE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "");
    BEZEL_EXPECT_TRUE(r.diagnostics.hasErrors());
    // …and the refusal NAMES the shape (§14.1 / §2.8.3 rule 4 / #10780).
    bool named = false;
    for (const auto& d : r.diagnostics.diagnostics())
        if (d.severity == bezel::Severity::Error &&
            d.message.find("cannot target the imported generic type") !=
                std::string::npos &&
            d.message.find("not yet monomorphized") != std::string::npos)
            named = true;
    BEZEL_EXPECT_TRUE(named);
}
