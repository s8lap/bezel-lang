// Regression tests for issue #10586 — a generic class's `Dictionary<string, T?>`
// FIELD stores its value RAW (a bare `int` inttoptr'd into the slot the tagged
// nullable carrier occupies) and takes `bz$valBoxFree` as its value disposer,
// so the store SEGFAULTs.
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §14.1 "Generic declarations" (v0.361): an instantiation is the
//     member obtained by substituting the type arguments for the type
//     parameters — so the body that runs at `HD<int>` is the MONOMORPHIZED
//     one, and the member's shape (and the element's category, §3.6 rule 2)
//     is fixed at the INSTANTIATION, not at the generic declaration.
//   * spec §7.2 (v0.361): a nullable VALUE type is carried by the tagged
//     `{ hasValue; value }` representation.
//   * spec §5.1 "Implicit conversions" (v0.361): "For any type `T`, `T`
//     implicitly converts to `T?`" — for a value type, the present-value
//     wrapping (§7.2).
//   * stdlib §4.8 (v0.361) / §28.11: `Dictionary<K, V>`'s value column
//     stores `V` in `V`'s OWN representation — a VALUE type is stored by
//     copy (in its carrier), NOT boxed; only an `Object`/interface value is
//     boxed (§8.6).
//
// THE DEFECT (MEASURED on the base, r30-c1).
//
//   Inside a MONOMORPHIZED generic body the dictionary's declared VALUE type
//   is still the DECLARATION's PLACEHOLDER (`T?`) — a Named TypeRef with NO
//   declaration — so `isNullableValueTy(T?)` is FALSE: the §7.2 carrier test
//   did not fire, the value was stored RAW, and the dictionary's value
//   disposer (chosen for the SAME unresolved type) freed that bogus pointer
//   as if it were a heap box. The base IR of the issue's own repro:
//
//       %14 = zext i32 %9 to i64
//       %15 = inttoptr i64 %14 to ptr        <-- the VALUE is not carried
//       call void @bz_dict_set_str_disposing(ptr %11, ..., ptr %15,
//                                            ptr @"bz$valBoxFree")
//
//   while the NON-GENERIC twin `Dictionary<string, int?>` boxes the 8-byte
//   carrier (`call ptr @malloc(i64 8)`) and frees THAT.
//
//   This is the dictionary-VALUE twin of #10128 (the dictionary LITERAL path,
//   fixed by resolving the value type through the ACTIVE monomorphization
//   before the carrier test) and of #10497 (the `Array<T?>` field).
//
// THE FIX.
//
//   The dictionary's VALUE type is resolved through the ACTIVE binding FIRST
//   — #568's `nullableTypeParamConcrete`, which KEEPS the `?` (plain
//   `resolveTypeParamRef` drops it, and the carrier needs it) — so the
//   carrier decision AND the carrier's PAYLOAD type are made on the concrete
//   instantiation (`int?`, `long?`, `Point?`), exactly as they are for a
//   non-generic `Dictionary<string, int?>`.
//
// Every row loops 200× (a one-shot build can hide a leak under the
// sanitizer's noise) and reads the DATA the fix builds — the stored value
// itself — so no row can pass on a constant. Each shape has TWO rows:
// `runAot` (the stdout + exit code) and `runAotChecked` — the house's
// ASan/LSan memory net, under which a leak (or a use-after-free /
// double-free) turns the run into `ran == false`.

#include "support/aot_support.hpp"  // runAot / runAotChecked — AOT + ASan/LSan
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The 200× loop — the dictionary is built, stored into and released hundreds
// of times under the sanitizer.
const char* kLoopOpen = "    for var i in 0..<200 do\n";

// ROW 1 — THE ISSUE'S OWN REPRO: a generic CLASS with a
// `Dictionary<string, T?>` FIELD, the INDEXER-SET (`ds!["k"] := v`) in the
// constructor, and the read back in a method.
//
// Base: SEGV (`AddressSanitizer: SEGV on unknown address`), nothing printed.
// Fixed: "False" (the value is not null) and "42" (the stored value) per
// iteration.
const std::string kIssueRepro =
    std::string("module M10586; "
                "public class HD<T> "
                "  public owned ds: Dictionary<string, T?>?; "
                "  public constructor(v: T) "
                "    ds := new Dictionary<string, T?>(); "
                "    ds![\"k\"] := v; "
                "  end constructor; "
                "  public method D1(): T? return ds![\"k\"]; end D1; "
                "end HD; "
                "public class Program "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var h := new HD<int>(42);\n"
    "      Console.WriteLine(h.D1() = null);\n"
    "      Console.WriteLine(h.D1()!);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// ROW 2 — the carrier's PAYLOAD WIDTH is the INSTANTIATION's: at `T = long`
// the carrier is `{i8 hasValue; i64}`, not the placeholder's `{i8, i32}` — so
// a lift that kept the placeholder's payload would store the wrong width (and
// the read back would decode the wrong bytes).
//
// Base: SEGV.
// Fixed: "False" and "42" per iteration.
const std::string kLongRepro =
    std::string("module M10586Long; "
                "public class HD<T> "
                "  public owned ds: Dictionary<string, T?>?; "
                "  public constructor(v: T) "
                "    ds := new Dictionary<string, T?>(); "
                "    ds![\"k\"] := v; "
                "  end constructor; "
                "  public method D1(): T? return ds![\"k\"]; end D1; "
                "end HD; "
                "public class Program "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var h := new HD<long>(42);\n"
    "      Console.WriteLine(h.D1() = null);\n"
    "      Console.WriteLine(h.D1()!);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// ROW 3 — the carrier's PAYLOAD is a STRUCT, not a scalar: the value type is
// a RECORD (`Point?` lowers to `{i8 hasValue; Point}`), so a lift that only
// handled the scalar payloads would store the record's bytes raw.
//
// Base: the record's bytes were read back as the placeholder carrier — the
// program printed "2" and "0" for a stored `Point(1, 2)` (no crash, wrong
// values).
// Fixed: "True", "1" and "2" per iteration.
const std::string kRecordRepro =
    std::string("module M10586Record; "
                "public record Point(X: int, Y: int); "
                "public class HD<T> "
                "  public owned ds: Dictionary<string, T?>?; "
                "  public constructor(v: T) "
                "    ds := new Dictionary<string, T?>(); "
                "    ds![\"k\"] := v; "
                "  end constructor; "
                "  public method D1(): T? return ds![\"k\"]; end D1; "
                "end HD; "
                "public class Program "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var h := new HD<Point>(new Point(1, 2));\n"
    "      var p := h.D1();\n"
    "      Console.WriteLine(p! <> null);\n"
    "      Console.WriteLine(p!.X);\n"
    "      Console.WriteLine(p!.Y);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// ROW 4 — the SIBLING store path: the same dictionary's `.Add(key, value)`
// (stdlib §4.8) reaches the same carrier decision through the CALL path
// (`tryLowerCollectionInstanceCall`), so the same root cause reaches it.
//
// Base: SEGV.
// Fixed: "False" and "42" per iteration.
const std::string kAddRepro =
    std::string("module M10586Add; "
                "public class HD<T> "
                "  public owned ds: Dictionary<string, T?>?; "
                "  public constructor(v: T) "
                "    var d := new Dictionary<string, T?>(); "
                "    d.Add(\"k\", v); "
                "    ds := d; "
                "  end constructor; "
                "  public method D1(): T? return ds![\"k\"]; end D1; "
                "end HD; "
                "public class Program "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var h := new HD<int>(42);\n"
    "      Console.WriteLine(h.D1() = null);\n"
    "      Console.WriteLine(h.D1()!);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// The expected stdout of a 200× loop that prints `line` each time.
std::string repeated(const std::string& line, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += line;
    return out;
}

// The program ran to completion: it compiled, it exited normally with the
// program's own exit code and the EXACT expected output, and the runtime's
// §28.9 over-release check did not fire.
void didNotCrash(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

// The ASan/LSan memory net (`runAotChecked`): the program ran, exited with
// the expected code, printed the expected output, and LEAKED NOTHING (a leak
// is reported by LeakSanitizer and turns the run into `ran == false`).
void checkedClean(const JitResult& r, int exitCode, const std::string& out) {
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, exitCode);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
}

}  // namespace

// ===========================================================================
// ROW 1 — THE ISSUE'S OWN REPRO, with the whole cycle repeated 200×.
//
// Base: the program SEGV'd on the read of the stored value, so the row
// failed on `r.ran` (and printed nothing).
// Fixed: "False" and "42" per iteration.
// ===========================================================================
BEZEL_TEST(dict_generic_nullable_value_indexer_set_10586,
           the_issue_repro_stores_the_value_in_the_nullable_carrier) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0, repeated("False\n42\n", 200));
}

// The same run under the house's ASan/LSan memory net: the dictionary (and
// the carrier box it holds) is freshly allocated on every iteration, so this
// row is what would catch a leak introduced by the boxing.
BEZEL_TEST(dict_generic_nullable_value_indexer_set_10586,
           the_issue_repro_stores_the_value_in_the_nullable_carrier_no_leak) {
    JitResult r = runAotChecked(kIssueRepro);
    checkedClean(r, 0, repeated("False\n42\n", 200));
}

// ===========================================================================
// ROW 2 — the carrier's payload WIDTH is the instantiation's (`{i8, i64}` at
// `T = long`).
//
// Base: SEGV.
// Fixed: "False" and "42" per iteration.
// ===========================================================================
BEZEL_TEST(dict_generic_nullable_value_indexer_set_10586,
           a_long_payload_is_carried_in_the_instantiations_carrier) {
    JitResult r = runAot(kLongRepro);
    didNotCrash(r, 0, repeated("False\n42\n", 200));
}

// The same program under the ASan/LSan memory net.
BEZEL_TEST(dict_generic_nullable_value_indexer_set_10586,
           a_long_payload_is_carried_in_the_instantiations_carrier_no_leak) {
    JitResult r = runAotChecked(kLongRepro);
    checkedClean(r, 0, repeated("False\n42\n", 200));
}

// ===========================================================================
// ROW 3 — the carrier's payload is a STRUCT (`Point?` lowers to
// `{i8 hasValue; Point}`).
//
// Base: the record's bytes were read back as the placeholder carrier — the
// program printed "2" and "0" for a stored `Point(1, 2)`.
// Fixed: "True", "1" and "2" per iteration.
// ===========================================================================
BEZEL_TEST(dict_generic_nullable_value_indexer_set_10586,
           a_record_payload_is_carried_in_the_instantiations_carrier) {
    JitResult r = runAot(kRecordRepro);
    didNotCrash(r, 0, repeated("True\n1\n2\n", 200));
}

// The same program under the ASan/LSan memory net.
BEZEL_TEST(dict_generic_nullable_value_indexer_set_10586,
           a_record_payload_is_carried_in_the_instantiations_carrier_no_leak) {
    JitResult r = runAotChecked(kRecordRepro);
    checkedClean(r, 0, repeated("True\n1\n2\n", 200));
}

// ===========================================================================
// ROW 4 — the SIBLING store path (`.Add(key, value)`, stdlib §4.8) reaches
// the same carrier decision through the CALL path.
//
// Base: SEGV.
// Fixed: "False" and "42" per iteration.
// ===========================================================================
BEZEL_TEST(dict_generic_nullable_value_indexer_set_10586,
           the_add_path_stores_the_value_in_the_nullable_carrier) {
    JitResult r = runAot(kAddRepro);
    didNotCrash(r, 0, repeated("False\n42\n", 200));
}

// The same program under the ASan/LSan memory net.
BEZEL_TEST(dict_generic_nullable_value_indexer_set_10586,
           the_add_path_stores_the_value_in_the_nullable_carrier_no_leak) {
    JitResult r = runAotChecked(kAddRepro);
    checkedClean(r, 0, repeated("False\n42\n", 200));
}
