// Regression tests for issue #9510 — a null `serialized optional` component
// was written as `WriteNull` by the record and choice-payload synthesizers.
//
// Spec §9.8 (v0.360), `serialized optional`: "On write, if the component is a
// nullable `T?` whose value is null, the field is omitted (rather than written
// as `WriteNull`)". The facade row
// json_binary_facade_spec_2_15.json_serialized_optional_null_field_omitted_on_write_spec_2_15
// pins a reference-typed (`string?`) record component in JSON. These rows pin
// the other shapes the fix covers:
//
//   * a VALUE-typed optional (`int?`, the `{i8 hasValue, T}` representation)
//     with a component after it — the field count BeginObject receives is the
//     number actually written (the #8090 / #9420 ruling), so the BINARY round
//     trip, which answers HasMoreElements from that count, still reads the
//     trailing component;
//   * a CHOICE payload's optional component, in JSON and in binary.
//
// Each row is RED on r30-c1 (the null was written: the JSON text named the
// field).

#include "support/aot_support.hpp"
#include "support/codegen_support.hpp"
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;

// spec §9.8 `serialized optional` on a record's value-typed `int?` component
// followed by a required one: the null is omitted from the JSON text, a
// present value is written, and both round-trip through JSON and binary with
// the trailing component intact.
BEZEL_TEST(codegen_serialized_optional_omit_9510,
           record_value_typed_optional_omitted_and_round_trips_spec_9_8) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record R(A: int, B: int? serialized optional, C: string): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var t := Json.ToText(new R(1, null, "cc"));
    Console.WriteLine(t.Contains("\"B\""));
    var back := Json.Parse<R>(t);
    Console.WriteLine(back.B = null);
    Console.WriteLine(back.C);
    Console.WriteLine(Json.ToText(new R(2, 7, "dd")).Contains("\"B\""));
    using var blob := Binary.ToBytes(new R(3, null, "ee"));
    var b1 := Binary.Parse<R>(blob.AsReadOnlySpan());
    Console.WriteLine(b1.B = null);
    Console.WriteLine(b1.C);
    using var blob2 := Binary.ToBytes(new R(4, 8, "ff"));
    var b2 := Binary.Parse<R>(blob2.AsReadOnlySpan());
    Console.WriteLine(b2.B ?? -1);
    Console.WriteLine(b2.C);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("False\nTrue\ncc\nTrue\nTrue\nee\n8\nff\n"));
}

// spec §9.8 `serialized optional` on a choice case's payload component: the
// null `author` is omitted from the case's JSON object, a present one is
// written, and the case round-trips through JSON and binary with the
// component after it intact.
BEZEL_TEST(codegen_serialized_optional_omit_9510,
           choice_payload_optional_omitted_and_round_trips_spec_9_8) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

choice Msg: ISerializable, IDeserializable
  Note(text: string, author: string? serialized optional, n: int), Ping;
end Msg;

public class Program
  public static method Main()
    var t := Json.ToText(Msg.Note("hi", null, 5));
    Console.WriteLine(t.Contains("author"));
    Console.WriteLine(Json.ToText(Msg.Note("hi", "zo", 5)).Contains("author"));
    Console.WriteLine(Show(Json.Parse<Msg>(t)));
    using var blob := Binary.ToBytes(Msg.Note("yo", null, 6));
    Console.WriteLine(Show(Binary.Parse<Msg>(blob.AsReadOnlySpan())));
  end Main;
  public static method Show(m: Msg): string
    return (case m of Note(var x, var a, var n) => x + " " + (a ?? "none") + " " + n.ToString(), Ping => "ping");
  end Show;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("False\nTrue\nhi none 5\nyo none 6\n"));
}
