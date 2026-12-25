// Spec-derived regression test for issue #11341 (narrow) — the value an
// expression-bodied property (or indexer) yields is NOT converted to the
// property's DECLARED type.
//
// §23.2 (v0.377), verbatim: "An expression-bodied property's (or indexer's)
// body is checked against the declared type". §5.1 (v0.377) says what
// "checked against" admits: the body's type converts to the declared type by
// the §5.1 table (`int` → `long`, `int` → `double`, …), and the nullable
// lifting lifts each conversion to the nullable forms ("`S?` implicitly
// converts to `T?` whenever `S` implicitly converts to `T` — a present value
// converts by the underlying conversion, `null` converts to `null`
// (`int?` → `long?`)"). A getter's expression body is the SAME position
// (§23.3: "a getter's expression body under the property's declared type
// (§23.3) is the same position").
//
// ── THE DEFECT ─────────────────────────────────────────────────────────────
//
// The property getter's inline read path applied only the nullable-VALUE
// wrap; it never applied the §5.1 conversion to the declared type. So:
//
//   * `public property Q: long => _u;` over `_u: int := -9` read the `int`
//     field's 32 bits and handed them to a 64-bit consumer ZERO-EXTENDED:
//     `4294967287` instead of `-9` — a SILENT WRONG VALUE, the shape issue
//     #11341 reports;
//   * `public property Q: double => _u;` over an `int` body reached the
//     `double`-to-string conversion call with the WRONG TYPE — an
//     IR-VERIFICATION ABORT (`Call parameter type does not match function
//     signature!`), a compiler crash on a valid program;
//   * `public property Q: long? => _u;` over `_u: int? := -9` reached the
//     `ret` as the `{i8, i32}` carrier where `{i8, i64}` was declared — an
//     IR-VERIFICATION ABORT too.
//
// The METHOD's `=>` body and the `return` statement both applied the
// conversion; the property getter did not.
//
// ── WHAT IS PINNED HERE ────────────────────────────────────────────────────
//
// Each case below is the issue's own defect shape, at one spelling of the
// getter (instance / static / interface slot / indexer / record / block form /
// a second module's own read). The oracle is the AOT one (`runAot`): the
// program is compiled, linked and executed, and its stdout is the value
// channel (§5.1's conversion is observable in the printed number).
//
// The `int` → `long` widening and the `int?` → `long?` lift are the two
// conversions that FAIL SILENTLY (the first) or ABORT THE COMPILER (the
// second) without this fix; the `int` → `double` widening is the third, and
// the block-form / indexer / record / static / null-conditional /
// interface-slot spellings are the faces the same rule reaches.
//
// Ten of the cases below are RED without this fix (the wrong value, or the
// compiler abort). The last TWO are BOUNDARY CONTROLS: they are green on the
// pre-fix compiler too, and they are here to pin the fix's DIRECTION — the
// conversion's signedness is the SOURCE's, and the bare-`T` → `T?` wrap
// still happens. Both are red under a plausible wrong fix (one that
// sign-extends every source, or one that lifts only the `S?` case and drops
// the bare wrap), which the commit body names.

#include "support/aot_support.hpp"   // runAot — the AOT oracle
#include "test_harness.hpp"

using bezel::test::runAot;
using bezel::test::runAotModules;
using bezel::test::ModuleSource;

namespace {

// Compile, link and run `src`; return its stdout. An empty string means the
// program did not run (a compile/link reject or a crash) — the caller then
// compares against the expected value and fails, which is the point: the
// pre-fix compiler ABORTS on several of these shapes.
std::string runStdout(const std::string& src) {
    auto r = runAot(src);
    if (!r.ran) return "<did-not-run>";
    return r.stdoutText;
}

}  // namespace

// ---------------------------------------------------------------------------
// 1. The issue's own repro: an `int` body at a `long` declared type.
//    Base: `4294967287`. With the fix: `-9`.
// per §23.2 / §5.1 (int -> long), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           instance_int_body_at_long_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private _u: int := -9; "
            "  public property Q: long => _u; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    using var c := new C(); "
            "    Console.WriteLine(c.Q); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 2. The same conversion at a STATIC property.
// per §23.2 / §5.1 (int -> long), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           static_int_body_at_long_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private static _u: int := -9; "
            "  public static property Q: long => _u; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    Console.WriteLine(C.Q); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 3. The same rule at the ACCESSOR-FUNCTION face: a read through an
//    INTERFACE-typed receiver goes through the itable slot, so the accessor
//    function's own body owes the conversion (§12.1 / §13). The §5.1 nullable
//    lifting is what this face was missing: the accessor applied the
//    WIDENING (`coerceNumericToType`) but had no `S?` → `T?` lift, so the
//    `{i8, i32}` carrier reached the `{i8, i64}` slot — an IR-verification
//    abort. Pre-fix: the compiler ABORTED.
// per §23.2 / §5.1 (int? -> long?), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           interface_slot_nullable_lift_int_to_long) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public interface IBox "
            "  readonly property Q: long?; "
            "end IBox; "
            "public class C : IBox "
            "  private _u: int? := -9; "
            "  public property Q: long? => _u; "
            "  destructor end destructor; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    using var c := new C(); "
            "    var b: IBox := c; "
            "    Console.WriteLine(b.Q ?? 0L); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 4. The INDEXER spelling of the same rule (§23.4: an indexer's body is
//    "checked against the declared type" too).
// per §23.2 / §23.4 / §5.1 (int -> long), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           indexer_int_body_at_long_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private _u: int := -9; "
            "  public property [i: int]: long => _u; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    using var c := new C(); "
            "    Console.WriteLine(c[0]); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 5. The RECORD spelling of the same rule (§9.2).
// per §23.2 / §9.2 / §5.1 (int -> long), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           record_int_body_at_long_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public record R "
            "  private _u: int; "
            "  public constructor(u: int) _u := u; end constructor; "
            "  public property Q: long => _u; "
            "end R; "
            "public class Program "
            "  public static method Main(): int "
            "    var r := new R(-9); "
            "    Console.WriteLine(r.Q); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 6. The BLOCK FORM's expression-bodied getter (`get => _u;`) — the same
//    declared-result position (§23.3).
// per §23.2 / §23.3 / §5.1 (int -> long), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           block_form_get_int_body_at_long_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private _u: int := -9; "
            "  public property Q: long "
            "    get => _u; "
            "  end Q; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    using var c := new C(); "
            "    Console.WriteLine(c.Q); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 7. The `int` → `double` row of the §5.1 table. Pre-fix this ABORTED THE
//    COMPILER (`Call parameter type does not match function signature!`:
//    `double %dbl.r0 = call ptr @bz_double_to_string_r(i32 %5)`) — a valid
//    program refused by a compiler crash.
// per §23.2 / §5.1 (int -> double), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           instance_int_body_at_double_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private _u: int := -9; "
            "  public property Q: double => _u; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    using var c := new C(); "
            "    Console.WriteLine(c.Q); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 8. The nullable lifting: §5.1's "`S?` implicitly converts to `T?` whenever
//    `S` implicitly converts to `T` — a present value converts by the
//    underlying conversion" (`int?` → `long?`). Pre-fix this ABORTED THE
//    COMPILER too (the `{i8, i32}` carrier reached a `{i8, i64}` slot).
// per §23.2 / §5.1 (int? -> long?), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           instance_nullable_int_body_at_long_nullable_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private _u: int? := -9; "
            "  public property Q: long? => _u; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    using var c := new C(); "
            "    Console.WriteLine(c.Q ?? 0L); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 9. BOUNDARY CONTROL — the bare-`T` → `T?` lift at a WIDER declared type
//    (§5.1: "`S` converts to `T?` via `S → T → T?`, so an `int` is
//    admissible where a `long?` is expected"). This case is GREEN on the
//    pre-fix compiler too (the pre-fix wrap already widened the payload);
//    it is here to pin that the fix keeps that wrap, and it is red under a
//    plausible wrong fix — one that lifts only the `S?` case and drops the
//    bare `T` → `T?` wrap.
// per §23.2 / §5.1 (int -> long?), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           instance_int_body_at_long_nullable_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private _u: int := -9; "
            "  public property Q: long? => _u; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    using var c := new C(); "
            "    Console.WriteLine(c.Q ?? 0L); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 10. The NULL-CONDITIONAL spelling (§7.5): `c?.Q` yields the property's
//     declared type, so the same conversion is owed on that path.
// per §23.2 / §7.5 / §5.1 (int -> long), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           null_conditional_int_body_at_long_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private _u: int := -9; "
            "  public property Q: long => _u; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    var c: C? := new C(); "
            "    Console.WriteLine(c?.Q ?? 0L); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "-9\n");
}

// ---------------------------------------------------------------------------
// 11. BOUNDARY CONTROL — the SIGNEDNESS of the conversion is the SOURCE's:
//     an UNSIGNED source zero-extends, so a `uint` body at a `long` declared
//     type is `4000000000`, not a sign-extended negative. This case is GREEN
//     on the pre-fix compiler too (the pre-fix read zero-extended the `uint`
//     as well); it is here to pin the direction and not just the width, and
//     it is red under a plausible wrong fix — one that sign-extends every
//     source, or that widens an unsigned source as if it were signed.
// per §23.2 / §5.1 (uint -> long), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           instance_uint_body_at_long_declared_type) {
    BEZEL_EXPECT_EQ(
        runStdout(
            "module M; "
            "import System; "
            "public class C "
            "  private _u: uint := 4000000000; "
            "  public property Q: long => _u; "
            "end C; "
            "public class Program "
            "  public static method Main(): int "
            "    using var c := new C(); "
            "    Console.WriteLine(c.Q); "
            "    return 0; "
            "  end Main; "
            "end Program;"),
        "4000000000\n");
}

// ---------------------------------------------------------------------------
// 12. A SECOND MODULE's OWN property: the importing module compiles its own
//     getter body, so the conversion is owed there too. Base: `4294967287`.
// per §23.2 / §5.1 (int -> long), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           second_module_own_property_int_body_at_long_declared_type) {
    std::vector<ModuleSource> mods;
    mods.push_back({"LibProp", R"BZ(
module LibProp;
import System;
public class C
  private _u: int := -9;
  public property Q: long => _u;
end C;
)BZ"});
    mods.push_back({"AppProp", R"BZ(
module AppProp;
import System;
import LibProp;
public class D
  private _u: int := -9;
  public property Q: long => _u;
end D;
public class Program
  public static method Main(): int
    using var d := new D();
    Console.WriteLine(d.Q);
    return 0;
  end Main;
end Program;
)BZ"});
    auto r = runAotModules(mods, "AppProp");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "-9\n");
}

// ---------------------------------------------------------------------------
// 13. A SECOND MODULE's read of an IMPORTED nullable property: the
//     `int?` → `long?` lift is owed on the imported read too. Base: the
//     compiler ABORTED (`IR verification failed`).
// per §23.2 / §5.1 (int? -> long?), v0.377
// ---------------------------------------------------------------------------
BEZEL_TEST(property_getter_declared_type_11341,
           second_module_imported_nullable_property_lift) {
    std::vector<ModuleSource> mods;
    mods.push_back({"LibProp", R"BZ(
module LibProp;
import System;
public class C
  private _u: int? := -9;
  public property Q: long? => _u;
end C;
)BZ"});
    mods.push_back({"AppProp", R"BZ(
module AppProp;
import System;
import LibProp;
public class Program
  public static method Main(): int
    using var c := new LibProp.C();
    Console.WriteLine(c.Q ?? 0L);
    return 0;
  end Main;
end Program;
)BZ"});
    auto r = runAotModules(mods, "AppProp");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, "-9\n");
}
