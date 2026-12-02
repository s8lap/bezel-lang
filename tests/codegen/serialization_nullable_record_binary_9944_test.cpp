// Codegen tests — stdlib §2.15 (v0.361) *Binary mapping* / spec §9.8
// (v0.361): a NON-NULL nullable component round-trips through Binary
// (issue #9944).
//
// THE DEFECT (measured on base r30-c1, `scripts/agent_check.sh --probe
// --asan`):
//
//   The binary format wrote a null as a single 0x00 byte
//   (`bz_binser_write_null`) and the reader decided "null vs value" by
//   PEEKING ONE BYTE (`bz_binder_try_read_null`: `data[pos] == 0` ⇒ null).
//   A nullable component's payload is written RAW (an int/long/double as
//   8 LE bytes, a bool as one byte, an enum as a name string), so any
//   payload whose FIRST wire byte is 0x00 was read back as null:
//
//     long? = 6000000000L  → LE64 `00 BC 0A 16 …` → read as null; the
//                              reader then consumed 1 byte of an 8-byte
//                              payload and the stream desynchronised
//                              ("Truncated binary input reading string
//                              data (§2.15) at byte offset 33").
//     double? = 3.5        → LE64 `00 00 00 00 00 00 0C 40` → same.
//     bool? = false        → one 0x00 byte → read as null — a SILENT
//                              wrong value ("1 False null tt", expected
//                              "1 True False tt").
//     byte? = byte(0)      → an 8-byte all-zero int payload → same
//                              desynchronisation.
//
//   The controls explain the shape: `int? = 5` (LE64 `05 00 …`) and
//   `Color? = Color.Blue` (an enum is encoded as a NAME STRING, §9.8) both
//   start with a non-zero byte and round-tripped; the null path
//   (`long? = null`) was correct.
//
// THE FIX (stdlib §2.15: "The binary format's tag encoding is internal to
// it", and the format "is not a stable interchange format across Bezel
// versions"): every binary VALUE is now a 1-byte kind tag followed by its
// payload, so a null (the NULL tag) is prefix-free-distinguishable from any
// value.  The tag lives in the runtime's value readers/writers, so a
// hand-driven agent write and the type-driven (facade) write stay
// byte-identical (stdlib §2.15's "byte-identical output" rule).
//
// The rows below are the issue's repro and its type-swapped siblings.  Each
// runs the round-trip 200 times under `runAotChecked` (AddressSanitizer +
// LeakSanitizer at exit) and asserts the exact output AND 0 leaked
// allocations.  The parsed record is scoped to the loop body on purpose: it
// holds a `string` component, so each round-trip's value is released when
// the iteration's scope ends (a record REASSIGNMENT does not release the
// old value's string — a separate, filed defect, not this one).
//
// BinarySerializer/BinaryDeserializer live in System.Serialization (stdlib
// §2.15) and are NOT auto-imported.

#include <iostream>
#include <string>

#include "support/aot_result_asserts.hpp"
#include "support/aot_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAotChecked;

namespace {

std::string diagnosticText(const JitResult& r) {
    std::string out;
    for (const auto& d : r.diagnostics.diagnostics()) {
        out += d.message;
        out += '\n';
    }
    return out;
}

// Ran to completion under the sanitizer leg (a toolchain SKIP fails the row),
// with the exact output, no AddressSanitizer report, and 0 leaked
// allocations / bytes from LeakSanitizer.
void expectClean(const JitResult& r, const std::string& out) {
    BEZEL_EXPECT_FALSE(bezel::test::checkedToolchainSkipped(r));
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 42);
    BEZEL_EXPECT_EQ(r.stdoutText, out);
    const std::string text = diagnosticText(r);
    BEZEL_EXPECT_TRUE(text.find("ERROR: AddressSanitizer") == std::string::npos);
    unsigned long long leakedBytes = 0, leakedAllocs = 0;
    const bool sawSummary =
        bezel::test::aot_detail::parseLeakSummary(text, leakedBytes, leakedAllocs);
    const unsigned long long leakedAllocations = sawSummary ? leakedAllocs : 0ull;
    const unsigned long long leakedByteCount = sawSummary ? leakedBytes : 0ull;
    if (sawSummary)
        std::cout << "    [ LEAK COUNT ] " << leakedAllocations
                  << " allocation(s) / " << leakedByteCount
                  << " byte(s) leaked (expected 0 / 0)\n";
    BEZEL_EXPECT_EQ(leakedAllocations, 0ull);
    BEZEL_EXPECT_EQ(leakedByteCount, 0ull);
    BEZEL_EXPECT_TRUE(text.find("ERROR: LeakSanitizer") == std::string::npos);
}

}  // namespace

// ===========================================================================
// #9944 — the issue's own repro: a NON-null `long?` component.
// ===========================================================================

// The issue's record, value and print, run 200 times.  Pre-fix: the FIRST
// round-trip raised "Truncated binary input reading string data (§2.15) at
// byte offset 33" (the reader had taken the payload's leading 0x00 byte for
// a null marker and lost the rest of the stream), so the program never
// printed the value and exited non-zero.  Post-fix: the value round-trips
// 200 times and the program prints it.
BEZEL_TEST(serialization_nullable_record_binary_9944,
           nullable_record_long_component_roundtrips_through_binary_9944_spec_9_8) {
    expectClean(runAotChecked(R"BZ(module M;
import System.Serialization;
public record R(Mid: int, C: long?, Tail: string): ISerializable, IDeserializable;
public class Program
  public static method Main(): int
    var r := 0;
    while r < 200 do
      using var blob := Binary.ToBytes(new R(1, 6000000000L, "tt"));
      var b := Binary.Parse<R>(blob.AsReadOnlySpan());
      if r = 199 then
        Console.WriteLine($"{b.Mid} {b.C <> null} {b.C} {b.Tail}");
      end;
      r := r + 1;
    end;
    return 42;
  end Main;
end Program;
)BZ"),
                "1 True 6000000000 tt\n");
}

// ===========================================================================
// #9944 — the `double?` sibling.
// ===========================================================================

// Pre-fix: "Unknown field in binary input (§2.15) at byte offset 33" — the
// reader consumed one byte of the eight-byte payload and the next field
// name was read out of the middle of the double's bits.
BEZEL_TEST(serialization_nullable_record_binary_9944,
           nullable_record_double_component_roundtrips_through_binary_9944_spec_9_8) {
    expectClean(runAotChecked(R"BZ(module M;
import System.Serialization;
public record R(Mid: int, C: double?, Tail: string): ISerializable, IDeserializable;
public class Program
  public static method Main(): int
    var r := 0;
    while r < 200 do
      using var blob := Binary.ToBytes(new R(1, 3.5, "tt"));
      var b := Binary.Parse<R>(blob.AsReadOnlySpan());
      if r = 199 then
        Console.WriteLine($"{b.Mid} {b.C <> null} {b.C} {b.Tail}");
      end;
      r := r + 1;
    end;
    return 42;
  end Main;
end Program;
)BZ"),
                "1 True 3.5 tt\n");
}

// ===========================================================================
// #9944 — the `bool?` sibling: the SILENT wrong value (no fault at all).
// ===========================================================================

// Pre-fix: "1 False null tt" — `false` is not null, but the one-byte
// payload `0x00` was read as the null marker, so the component came back
// null and the program said so.  This row is the one that fails on the base
// WITHOUT an exception, so it is the row that pins the wrong VALUE.
BEZEL_TEST(serialization_nullable_record_binary_9944,
           nullable_record_bool_component_roundtrips_through_binary_9944_spec_9_8) {
    expectClean(runAotChecked(R"BZ(module M;
import System.Serialization;
public record R(Mid: int, C: bool?, Tail: string): ISerializable, IDeserializable;
public class Program
  public static method Main(): int
    var r := 0;
    while r < 200 do
      using var blob := Binary.ToBytes(new R(1, false, "tt"));
      var b := Binary.Parse<R>(blob.AsReadOnlySpan());
      if r = 199 then
        Console.WriteLine($"{b.Mid} {b.C <> null} {b.C} {b.Tail}");
      end;
      r := r + 1;
    end;
    return 42;
  end Main;
end Program;
)BZ"),
                "1 True False tt\n");
}

// ===========================================================================
// #9944 — the `float?` sibling (the same 8-byte LE payload as `double?`).
// ===========================================================================

// Pre-fix: "Unknown field in binary input (§2.15) at byte offset 33" — a
// `float` is written as the same 8-byte LE payload as a `double`, so
// `1.5f` (LE64 `00 00 C0 3F 00 00 00 00`) has a leading 0x00 byte and was
// read as null.  The issue names `long?` / `double?` / `bool?`; this row
// covers the sibling the issue's root cause reaches but does not name.
BEZEL_TEST(serialization_nullable_record_binary_9944,
           nullable_record_float_component_roundtrips_through_binary_9944_spec_9_8) {
    expectClean(runAotChecked(R"BZ(module M;
import System.Serialization;
public record R(Mid: int, C: float?, Tail: string): ISerializable, IDeserializable;
public class Program
  public static method Main(): int
    var r := 0;
    while r < 200 do
      using var blob := Binary.ToBytes(new R(1, 1.5f, "tt"));
      var b := Binary.Parse<R>(blob.AsReadOnlySpan());
      if r = 199 then
        Console.WriteLine($"{b.Mid} {b.C <> null} {b.C} {b.Tail}");
      end;
      r := r + 1;
    end;
    return 42;
  end Main;
end Program;
)BZ"),
                "1 True 1.5 tt\n");
}

// ===========================================================================
// #9944 — the `byte?` sibling (the issue's own comment).
// ===========================================================================

// Pre-fix: "Unknown field in binary input (§2.15) at byte offset 33" — a
// `byte` is written as an 8-byte int, so `byte(0)` is eight zero bytes and
// the leading one was taken for the null marker.  `byte(7)` round-tripped
// (its first byte is non-zero), which is why the defect looked like a
// width problem.
BEZEL_TEST(serialization_nullable_record_binary_9944,
           nullable_record_byte_component_roundtrips_through_binary_9944_spec_9_8) {
    expectClean(runAotChecked(R"BZ(module M;
import System.Serialization;
public record R(Mid: int, C: byte?, Tail: string): ISerializable, IDeserializable;
public class Program
  public static method Main(): int
    var r := 0;
    while r < 200 do
      using var blob := Binary.ToBytes(new R(1, byte(0), "tt"));
      var b := Binary.Parse<R>(blob.AsReadOnlySpan());
      if r = 199 then
        Console.WriteLine($"{b.Mid} {b.C <> null} {b.C} {b.Tail}");
      end;
      r := r + 1;
    end;
    return 42;
  end Main;
end Program;
)BZ"),
                "1 True 0 tt\n");
}

// ===========================================================================
// #9944 — the same defect in a COLLECTION component (a nullable element).
// ===========================================================================

// The same ambiguity, one level down: a nullable ELEMENT of an owned
// collection has no field-value length prefix to lean on, so the element's
// payload is ambiguous with the null marker exactly as a component's is.
// Pre-fix: "2 False False" — the non-null element 6000000000L read back as
// null (and the null element did too, so the array was all nulls).
BEZEL_TEST(serialization_nullable_record_binary_9944,
           nullable_record_collection_element_roundtrips_through_binary_9944_spec_9_8) {
    expectClean(runAotChecked(R"BZ(module M;
import System.Serialization;
public class Box: ISerializable, IDeserializable
  public owned Tags: Array<long?> := new Array<long?>();
  public constructor(owned tags: Array<long?>)
    Tags := tags;
  end constructor;
end Box;
public class Program
  public static method Main(): int
    using var src := new Box(new Array<long?>());
    src.Tags.Add(6000000000L);
    src.Tags.Add(null);
    var r := 0;
    while r < 200 do
      using var blob := Binary.ToBytes(src);
      using var back := Binary.ParseOwned<Box>(blob.AsReadOnlySpan());
      if (back.Tags.Count <> 2) or (back.Tags[0] = null) or (back.Tags[1] <> null) then
        Console.WriteLine($"bad {back.Tags.Count} {back.Tags[0] <> null} {back.Tags[1] <> null}");
        return 1;
      end;
      r := r + 1;
    end;
    Console.WriteLine("2 True True");
    return 42;
  end Main;
end Program;
)BZ"),
                "2 True True\n");
}
