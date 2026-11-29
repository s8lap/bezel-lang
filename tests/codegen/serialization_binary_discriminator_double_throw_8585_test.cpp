// Codegen tests — §9.8 / §28.3 (v0.360): a TRUNCATED binary choice or
// polymorphic payload raises SerializationException exactly once and leaks
// nothing (issue #8585).
//
// The binary `$case` / `$type` discriminator readers
// (bz_binder_read_case_discriminator / bz_binder_read_poly_discriminator)
// read the reserved key and then the discriminator string with
// bz_binder_read_bz_string, which itself raises on truncation (#2403). Each
// reader then raised a SECOND time ("missing field name" / "failed to read
// ... binary value"), overwriting the pending-exception slot and orphaning
// the first exception: three allocations (the exception object and its two
// strings) leaked per read. This is the #2427 / #2432 double-throw shape,
// fixed there for the JSON path only.
//
// What the spec requires: §9.8 — malformed (here truncated) input raises
// `SerializationException`; §28.3 — the raised exception is the one the
// handler catches and discharges, so nothing is left behind.
//
// Every row runs under `runAotChecked` (AddressSanitizer + LeakSanitizer at
// exit), loops the failing read at least 50 times, and asserts both the exact
// output and 0 leaked allocations.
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

// The issue's verbatim repro: a choice payload cut at 10 bytes (inside the
// `$case` key), read 50 times. Pre-fix: prints 0, then LeakSanitizer reports
// 150 allocations (50 reads x 3).
BEZEL_TEST(serialization_binary_discriminator_double_throw_8585,
           choice_truncated_in_case_key_leaks_nothing_8585_spec_9_8) {
    expectClean(runAotChecked(R"BZ(module M; import System.Serialization;
choice P: ISerializable, IDeserializable
  Note(text: string, n: int, author: string), Ping;
end P;
class C
  static method One(bytes: OwningBuffer<byte>, cut: int): int
    using var d := new BinaryDeserializer(bytes.AsReadOnlySpan(0, cut));
    try
      var x := P.Deserialize(d);
      return 1;
    catch SerializationException => return 0;
    end;
  end One;
  public static method Main(): int
    var src := P.Note("te" + "xt", 5, "au" + "th");
    using var s := new BinarySerializer();
    src.Serialize(s);
    using var bytes := s.ToBytes();
    if 10 > bytes.Length then Console.WriteLine("skip"); return 42; end;
    var ok := 0;
    var r := 0;
    while r < 50 do
      ok := ok + One(bytes, 10);
      r := r + 1;
    end;
    Console.WriteLine(ok);
    return 42;
  end Main;
end C;
)BZ"),
                "0\n");
}

// The `$type` sibling: a class with a polymorphic owned component, cut at
// EVERY strict prefix (so the cuts inside the `$type` key and the
// discriminator value are covered whatever the layout), 50 rounds. Every
// prefix raises; the whole payload round-trips.
BEZEL_TEST(serialization_binary_discriminator_double_throw_8585,
           polymorphic_component_every_prefix_leaks_nothing_8585_spec_9_8) {
    expectClean(runAotChecked(R"BZ(module M; import System.Serialization;
abstract class Shape : ISerializable, IDeserializable
  polymorphic("circle": Circle, "square": Square);
  public abstract method Kind(): int;
end Shape;
class Circle : Shape, ISerializable, IDeserializable
  public property Name: string;
  public property Radius: double;
  public constructor(name: string, radius: double) Name := name; Radius := radius; end constructor;
  public override method Kind(): int return 1; end Kind;
end Circle;
class Square : Shape, ISerializable, IDeserializable
  public property Side: double;
  public constructor(side: double) Side := side; end constructor;
  public override method Kind(): int return 2; end Kind;
end Square;
class P : ISerializable, IDeserializable
  public owned S: Shape;
  public property T: string;
  public constructor(owned s: Shape, t: string) S := s; T := t; end constructor;
end P;
class C
  public static method Main(): int
    using var src := new P(new Circle("ci" + "rc", 5.0), "ta" + "il");
    using var s := new BinarySerializer();
    src.Serialize(s);
    using var bytes := s.ToBytes();
    var n := bytes.Length;
    var caught := 0;
    var ok := 0;
    var round := 0;
    while round < 50 do
      var cut := 0;
      while cut <= n do
        using var d := new BinaryDeserializer(bytes.AsReadOnlySpan(0, cut));
        try
          using var x := P.Deserialize(d);
          ok := ok + 1;
        catch SerializationException => caught := caught + 1;
        end;
        cut := cut + 1;
      end;
      round := round + 1;
    end;
    Console.WriteLine(ok);
    Console.WriteLine(caught = 50 * n);
    return 42;
  end Main;
end C;
)BZ"),
                "50\nTrue\n");
}
