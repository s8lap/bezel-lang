// Regression tests for issue #9508 — the JSON reader ignored
// `JsonOptions.MaxDepth`.
//
// stdlib §2.15 (v0.360) declares `MaxDepth: int // nesting guard; 64 when no
// options are passed` on JsonOptions, and §2.15 Errors: "Malformed input, a
// type mismatch, a missing required field, or a depth-limit violation raises
// `SerializationException`". The facade row
// json_binary_facade_spec_2_15.json_parse_max_depth_option_enforced_spec_2_15
// pins `Json.Parse<T>(doc, options)` on nested records. These rows pin the
// other routes into a nested container:
//
//   * the issue's literal repro — the AGENT path (`new JsonDeserializer(text,
//     options)` + `T.Deserialize(d)`);
//   * nested ARRAYS read through the IDeserializer surface
//     (bz_binder_begin_array);
//   * a deep value in an UNKNOWN field skipped under IgnoreUnknownFields —
//     the skip path nests into the input too, so the guard applies to it.
//
// The exact boundary (whether the root container counts as depth 1) is not
// specified (#9508), so every row nests well past the limit on either reading
// and checks that a generous MaxDepth reads the same document. Each row is RED
// on r30-c1 (no read-side guard: the tight read printed "no fault").

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

// stdlib §2.15 JsonOptions.MaxDepth + Errors: the issue's repro, verbatim in
// substance — three nested objects read through a JsonDeserializer built
// with MaxDepth 1 raise; with MaxDepth 64 they read.
BEZEL_TEST(codegen_json_read_max_depth_9508,
           json_deserializer_agent_path_enforces_max_depth_stdlib_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record L3(V: int): ISerializable, IDeserializable;
public record L2(In: L3): ISerializable, IDeserializable;
public record L1(In: L2): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var doc := "{\"In\": {\"In\": {\"V\": 9}}}";
    var wide := new JsonOptions(false, 2, false, false, 64);
    using var d1 := new JsonDeserializer(doc, wide);
    Console.WriteLine(L1.Deserialize(d1).In.In.V);
    var o := new JsonOptions(false, 2, false, false, 1);
    using var d := new JsonDeserializer(doc, o);
    try
      var q := L1.Deserialize(d);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("9\ncaught\n"));
}

// stdlib §2.15: arrays are containers the guard counts — read through the
// IDeserializer agent surface (`BeginArray`), three nested arrays raise under
// MaxDepth 1 and read under MaxDepth 64. (A serialization-eligible type cannot
// hold an array of arrays, §9.8, so the nesting is read by hand.)
BEZEL_TEST(codegen_json_read_max_depth_9508,
           nested_arrays_count_against_max_depth_stdlib_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Program
  static method Deep(maxDepth: int): string
    var o := new JsonOptions(false, 2, false, false, maxDepth);
    using var d := new JsonDeserializer("[[[7]]]", o);
    try
      _ := d.BeginArray();
      _ := d.BeginArray();
      _ := d.BeginArray();
      var v := d.ReadInt();
      d.EndArray();
      d.EndArray();
      d.EndArray();
      return v.ToString();
    catch SerializationException => return "caught";
    end;
  end Deep;
  public static method Main()
    Console.WriteLine(Deep(64));
    Console.WriteLine(Deep(1));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// stdlib §2.15 Unknown-field policy + JsonOptions.MaxDepth: SkipValue
// "consumes the value including any nested object/array structure" — that
// structure is still nesting in the input, so an unknown field four
// containers deep raises under MaxDepth 2 even with IgnoreUnknownFields set,
// and is skipped cleanly under MaxDepth 64.
BEZEL_TEST(codegen_json_read_max_depth_9508,
           skipped_unknown_field_nesting_counts_against_max_depth_stdlib_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record P(V: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var doc := "{\"V\": 5, \"X\": {\"a\": {\"b\": [{\"c\": 1}]}}}";
    var wide := new JsonOptions(false, 2, false, true, 64);
    Console.WriteLine(Json.Parse<P>(doc, wide).V);
    var tight := new JsonOptions(false, 2, false, true, 2);
    try
      var q := Json.Parse<P>(doc, tight);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("5\ncaught\n"));
}
