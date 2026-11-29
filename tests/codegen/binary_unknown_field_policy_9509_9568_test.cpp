// Codegen tests — stdlib §2.15 (v0.360) *Unknown-field policy* on the
// BINARY agent path (issues #9509, #9568).
//
// stdlib §2.15: "A field present in the input that matches no declared
// component of the target type is, by default, a `SerializationException`
// ... It is therefore configured on the deserializer: ... the
// `ignoreUnknownFields` parameter (default `false`) of the
// `BinaryDeserializer` constructors ... When set, the deserializer skips an
// unrecognized field's value (via `IDeserializer.SkipValue`, §2.14, which
// consumes the value including any nested object/array structure) and
// continues rather than raising."
//
// These rows drive the agents directly (no facade), so no document-exhaustion
// assertion can stand in for the policy: the agent path "deliberately carries
// no such fault: its cursor may rest mid-stream for a subsequent read (the
// multi-value idiom)" (stdlib §2.15 *Facade faults*).
//
// BinarySerializer/BinaryDeserializer live in System.Serialization (stdlib
// §2.15) and are NOT auto-imported.

#include <string>

#include "support/aot_support.hpp"   // runAot
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

// ===========================================================================
// #9509 — the strict (default) policy raises on an unknown field.
// ===========================================================================

// The issue's repro: a Point3 blob read as a 2-field record. Pre-fix the
// read returned without a fault ("no fault").
BEZEL_TEST(binary_unknown_field_policy_9509_9568,
           strict_default_record_unknown_trailing_field_raises_9509_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;
import System.Serialization;
public record Point(X: int, Y: int): ISerializable, IDeserializable;
public record Point3(X: int, Y: int, Z: int): ISerializable, IDeserializable;
public class Program
  public static method Main()
    using var bs := new BinarySerializer();
    var p3 := new Point3(1, 2, 3);
    p3.Serialize(bs);
    using var blob := bs.ToBytes();
    using var bd := new BinaryDeserializer(blob.AsReadOnlySpan());
    try
      var q := Point.Deserialize(bd);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\n"));
}

// The class reader (a separate synthesized emitter) with the policy spelled
// out as `false`. Pre-fix the unknown trailing `Extra` was "skipped" by a
// guessed length and the read returned without a fault.
BEZEL_TEST(binary_unknown_field_policy_9509_9568,
           strict_explicit_false_class_unknown_trailing_field_raises_9509_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;
import System.Serialization;
public class Box: ISerializable, IDeserializable
  public property V: int;
  public property Name: string;
  public constructor(v: int, name: string)
    V := v;
    Name := name;
  end constructor;
end Box;
public class BoxPlus: ISerializable, IDeserializable
  public property V: int;
  public property Name: string;
  public property Extra: int;
  public constructor(v: int, name: string, extra: int)
    V := v;
    Name := name;
    Extra := extra;
  end constructor;
end BoxPlus;
public class Program
  public static method Main()
    using var bs := new BinarySerializer();
    using var src := new BoxPlus(7, "box", 99);
    src.Serialize(bs);
    using var blob := bs.ToBytes();
    using var bd := new BinaryDeserializer(blob.AsReadOnlySpan(), false);
    try
      using var q := Box.Deserialize(bd);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\n"));
}
