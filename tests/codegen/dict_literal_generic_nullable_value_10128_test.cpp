// Regression tests for issue #10128 — a `Dictionary<string, T?>` LITERAL in a
// generic method SEGFAULTS on read at a NULLABLE VALUE type (`T = int`).
//
// WHAT THE DOCUMENTS REQUIRE.
//
//   * spec §15.4 "Collection literals" (v0.361): "the sub-expression right of
//     the colon is the value (type `V`)" — a dictionary literal's value is of
//     the target's declared VALUE type; and "a collection literal has no
//     standalone type. It is well-typed only in a context that provides the
//     target type" — the enclosing method's return type supplies it.
//   * spec §14.1 "Generic declarations" (v0.361): an instantiation is the
//     member obtained by substituting the type arguments — so the body that
//     runs at `D<int>` is the MONOMORPHIZED one, and the member's shape (and
//     the element's category, §3.6 rule 2) is fixed at the INSTANTIATION.
//   * spec §5.1 "Implicit conversions" (v0.361): "For any type `T`, `T`
//     implicitly converts to `T?`" — and §7.2's nullable VALUE type lowers to
//     the tagged `{i8 hasValue; T value}` carrier.
//   * spec §3.6 rule 2 (v0.361): the element category is fixed at the
//     INSTANTIATION, not at the generic declaration.
//
// THE DEFECT (MEASURED on the base, r30-c1 = 17c63b7f8).
//
//   `materializeHeapDictLiteralImpl`'s `encodeVal`
//   (src/codegen/LlvmBackend_Setup.cpp) lifts a dictionary literal's VALUE to
//   the nullable carrier through the shared `liftDictValueToNullableStruct`,
//   whose first line is
//
//       if (!valTy || !isNullableValueTy(valTy)) return v;
//
//   Inside a MONOMORPHIZED generic body the dictionary's `V` is still the
//   DECLARATION's placeholder (`T?`) — a Named TypeRef with no declaration —
//   so `isNullableValueTy(T?)` is FALSE, the lift is skipped, and the value
//   (a bare `i32`) is `inttoptr`'d into the value slot the 8-byte carrier
//   occupies. The read back dereferences that bogus pointer:
//
//       AddressSanitizer: SEGV on unknown address 0x000000000009
//
//   (`0x9` is the VALUE 9 inttoptr'd). This is the Dictionary-VALUE twin of
//   #10095's Array-ELEMENT half, which was fixed by resolving the element
//   type through the ACTIVE monomorphization binding before the carrier test
//   (`git show 444c1f78f`).
//
//   MEASURED on the base: `D<int>` SEGVs (the value 9); the same literal at a
//   NULLABLE REFERENCE type (`T = string`, `T = Dog`) is fine, because a
//   nullable reference has no carrier — the pointer is stored as it is.
//
// THE FIX.
//
//   The literal's VALUE type is resolved through the ACTIVE binding FIRST —
//   #568's `nullableTypeParamConcrete`, which KEEPS the `?` (plain
//   `resolveTypeParamRef` drops it, and the carrier needs it) — so the
//   carrier decision and the carrier's PAYLOAD type are made on the concrete
//   instantiation (`int?`), exactly as they are for a non-generic
//   `Dictionary<string, int?>`.
//
// Every row loops 200× (a one-shot build can hide a leak under the
// sanitizer's noise) and reads the DATA the fix builds, so no row can pass on
// a constant. Each shape has TWO rows: `runAot` (the stdout + exit code) and
// `runAotChecked` — the house's ASan/LSan memory net, under which a leak (or
// a use-after-free / double-free) turns the run into `ran == false`.

#include "support/aot_support.hpp"  // runAot / runAotChecked — AOT + ASan/LSan
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

namespace {

// The 200× loop — the literal is built and released hundreds of times under
// the sanitizer.
const char* kLoopOpen = "    for var i in 0..<200 do\n";

// ROW 1 — THE ISSUE'S OWN REPRO, in its BLOCK form (the literal spelled as
// `return [..];`): a generic method at `owned Dictionary<string, T?>`, called
// at `D<int>`.
//
// Base: the program printed the Count and then SEGV'd on the read
// (`SEGV on unknown address 0x000000000009`).
// Fixed: "2" and "9" per iteration.
const std::string kIssueRepro =
    std::string("module M10128; "
                "public class Program "
                "  public static method D<T>(t: T): owned Dictionary<string, T?> "
                "    return [\"a\": t, \"b\": t]; "
                "  end D; "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var dd := Program.D<int>(9);\n"
    "      Console.WriteLine(dd.Count);\n"
    "      Console.WriteLine(dd[\"b\"]!);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// ROW 2 — the same defect in the ARROW form of the body (§22.2: "`=> expression`
// replaces the block", so the two spellings must agree).
//
// Base: SEGV, same address.
// Fixed: "2" and "9" per iteration.
const std::string kArrowRepro =
    std::string("module M10128Arrow; "
                "public class Program "
                "  public static method D<T>(t: T): owned Dictionary<string, T?> "
                "    => [\"a\": t, \"b\": t]; "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var dd := Program.D<int>(9);\n"
    "      Console.WriteLine(dd.Count);\n"
    "      Console.WriteLine(dd[\"b\"]!);\n"
    "    end for;\n"
    "    return 0;\n"
    "  end Main; "
    "end Program;";

// ROW 3 — the carrier's PAYLOAD is a STRUCT, not a scalar: the value type is
// a RECORD (`Point?` lowers to `{i8 hasValue; Point}`), so a lift that only
// handled the scalar payloads would store the record's bytes raw.
//
// Base: `AddressSanitizer: heap-buffer-overflow`, READ of size 12.
// Fixed: "2" and "3" per iteration (the record's `X`).
const std::string kRecordRepro =
    std::string("module M10128Record; "
                "record Point(X: int, Y: int); "
                "public class Program "
                "  public static method D<T>(t: T): owned Dictionary<string, T?> "
                "    return [\"a\": t, \"b\": t]; "
                "  end D; "
                "  public static method Main(): int ") +
    kLoopOpen +
    "      using var dd := Program.D<Point>(new Point(3, 4));\n"
    "      Console.WriteLine(dd.Count);\n"
    "      Console.WriteLine(dd[\"b\"]!.X);\n"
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
// ROW 1 — THE ISSUE'S OWN REPRO (the BLOCK form), with the call repeated
// 200×.
//
// Base: the program printed "2" and then SEGV'd on the read of `dd["b"]!`
// (`SEGV on unknown address 0x000000000009`), so the row failed on `r.ran`.
// Fixed: "2" and "9" per iteration.
// ===========================================================================
BEZEL_TEST(dict_literal_generic_nullable_value_10128,
           the_issue_repro_block_form_reads_the_stored_value) {
    JitResult r = runAot(kIssueRepro);
    didNotCrash(r, 0, repeated("2\n9\n", 200));
}

// The same run under the house's ASan/LSan memory net: the dictionary is
// freshly allocated on every iteration (and every stored value is a freshly
// boxed carrier), so this row is what would catch a leak introduced by
// materialising the literal.
BEZEL_TEST(dict_literal_generic_nullable_value_10128,
           the_issue_repro_block_form_reads_the_stored_value_no_leak) {
    JitResult r = runAotChecked(kIssueRepro);
    checkedClean(r, 0, repeated("2\n9\n", 200));
}

// ===========================================================================
// ROW 2 — the ARROW form of the same body (§22.2: "`=> expression` replaces
// the block", so the two spellings of one body must agree).
//
// Base: SEGV, the same address.
// Fixed: "2" and "9" per iteration.
// ===========================================================================
BEZEL_TEST(dict_literal_generic_nullable_value_10128,
           the_arrow_form_of_the_issue_repro_reads_the_stored_value) {
    JitResult r = runAot(kArrowRepro);
    didNotCrash(r, 0, repeated("2\n9\n", 200));
}

// The same program under the ASan/LSan memory net.
BEZEL_TEST(dict_literal_generic_nullable_value_10128,
           the_arrow_form_of_the_issue_repro_reads_the_stored_value_no_leak) {
    JitResult r = runAotChecked(kArrowRepro);
    checkedClean(r, 0, repeated("2\n9\n", 200));
}

// ===========================================================================
// ROW 3 — the carrier's PAYLOAD is a RECORD, not a scalar (`Point?` lowers to
// `{i8 hasValue; Point}`), so the lift must handle the struct payload.
//
// Base: `AddressSanitizer: heap-buffer-overflow` (READ of size 12) — the
// record's bytes were stored raw.
// Fixed: "2" and "3" per iteration.
// ===========================================================================
BEZEL_TEST(dict_literal_generic_nullable_value_10128,
           a_record_payload_is_lifted_to_the_nullable_carrier) {
    JitResult r = runAot(kRecordRepro);
    didNotCrash(r, 0, repeated("2\n3\n", 200));
}

// The same program under the ASan/LSan memory net — the row that would catch
// a leak of the boxed carrier.
BEZEL_TEST(dict_literal_generic_nullable_value_10128,
           a_record_payload_is_lifted_to_the_nullable_carrier_no_leak) {
    JitResult r = runAotChecked(kRecordRepro);
    checkedClean(r, 0, repeated("2\n3\n", 200));
}
