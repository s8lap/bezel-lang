// Spec-derived tests (MILESTONE STEP 1, expected RED on the base) for feature F6,
// issue #2349: the one-shot serialization facades `Json` and `Binary`.
//
// Normative source: stdlib v0.360 section 2.15 "Concrete serialization formats"
// (the `Json` / `Binary` static-class declarations, "Each facade member is
// defined ... as the corresponding agent sequence", "The write family is
// ordinary generic code; the read family is compiler-known", "Ownership at
// the facade", "Facade faults", "Errors", "Unknown-field policy"), stdlib
// section 2.14 (the vocabulary and the three Deserialize factory shapes),
// and language spec section 9.8 (serialization synthesis), v0.360.
//
// Every row drives the REAL AOT path (runAot; runAotChecked for the
// leak-sensitive rows, each looped 100x where one iteration could hide a
// one-shot leak). Runtime rows assert the exact stdout AND the exit code;
// rejection rows assert the specific diagnostic needle AND a real
// `<path>:<line>:<col>:` location on the line carrying the offending
// statement (marked `// BAD` in the program text). No row asserts the exact
// text of a JSON document unless the stdlib states it: the facade output is
// pinned through byte-identity with the agent sequence (stdlib 2.15), the
// stdlib-stated enum spelling, and substring facts.
//
// Rows whose name or comment carries "#2337" additionally depend on
// `SerializationException.Offset/Line/Column` (declared in stdlib 2.15, not
// yet implemented on the base: reading any of them is a compile error).
// They stay in this file because the stdlib states the surface normatively.
//
// The implementation is a later milestone step and MUST NOT modify this file
// except for an explained test bug.

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains / failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"   // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;


// ===========================================================================
// write family (ToText / ToBytes)
// ===========================================================================

// Json.ToText then Json.Parse over a record round-trips by value.
// Spec: stdlib 2.15 one-shot facades (`Json.ToText<T>(value): string`, `Json.Parse<T>(text: string): T`); corpus l2_15_0001, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_parse_record_round_trip_string_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Point(3, 4);
    var text := Json.ToText(p);
    var q := Json.Parse<Point>(text);
    Console.WriteLine(q.X);
    Console.WriteLine(q.Y);
    Console.WriteLine(q = p);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n4\nTrue\n"));
}

// the explicit-type-argument spelling Json.ToText<Point>(p) is the same member.
// Spec: stdlib 2.15 (`public static method ToText<T>(value: T): string where T: ISerializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_explicit_type_argument_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Point(3, 4);
    Console.WriteLine(Json.ToText<Point>(p) = Json.ToText(p));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// Json.ToText equals the hand-driven JsonSerializer sequence.
// Spec: stdlib 2.15 ("byte-identical output: a facade write and a hand-driven agent write of the same value under the same options produce identical bytes"; `ToString()` for `ToText`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_byte_identical_to_agent_sequence_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Point(3, 4);
    using var s := new JsonSerializer();
    p.Serialize(s);
    Console.WriteLine(Json.ToText(p) = s.ToString());
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// Json.ToBytes equals the hand-driven JsonSerializer.ToBytes() bytes.
// Spec: stdlib 2.15 (byte-identical output; `ToBytes()` for `ToBytes`; `ToBytes<T>(value): owned OwningBuffer<byte>`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_tobytes_byte_identical_to_agent_sequence_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Point(3, 4);
    using var s := new JsonSerializer();
    p.Serialize(s);
    using var a := s.ToBytes();
    using var b := Json.ToBytes(p);
    var same := a.Length = b.Length;
    for var i in 0..<a.Length do
      if a[i] <> b[i] then
        same := false;
      end;
    end;
    Console.WriteLine(same);
    Console.WriteLine(b.Length > 0);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\n"));
}

// Json.ToBytes decodes (UTF-8) to exactly Json.ToText, non-ASCII included.
// Spec: stdlib 2.15 (`JsonSerializer.ToBytes()` "UTF-8 encoded result"; `ToString()` "UTF-8 -> string"; facade members are those accessors), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_tobytes_is_utf8_of_totext_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Person("Zoë 日本語 😀", 30, true);
    using var blob := Json.ToBytes(p);
    Console.WriteLine(Encoding.UTF8.GetString(blob.AsReadOnlySpan()) = Json.ToText(p));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// Json.ToText(value, options) equals the agent built with the same JsonOptions.
// Spec: stdlib 2.15 ("the options overloads thread to the JsonSerializer constructor"; `JsonOptions` Indented / IndentWidth; byte-identical output under the same options), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_options_threaded_to_serializer_constructor_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Point(3, 4);
    var o2 := new JsonOptions(true, 2, false, false, 64);
    var o4 := new JsonOptions(true, 4, false, false, 64);
    using var s2 := new JsonSerializer(o2);
    p.Serialize(s2);
    using var s4 := new JsonSerializer(o4);
    p.Serialize(s4);
    Console.WriteLine(Json.ToText(p, o2) = s2.ToString());
    Console.WriteLine(Json.ToText(p, o4) = s4.ToString());
    Console.WriteLine(Json.ToText(p, o2) <> Json.ToText(p));
    Console.WriteLine(Json.ToText(p, o2) <> Json.ToText(p, o4));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\nTrue\n"));
}

// Json.ToBytes(value, options) equals the agent bytes under the same JsonOptions.
// Spec: stdlib 2.15 (`ToBytes<T>(value, options)`; options threaded to the JsonSerializer constructor; byte-identical), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_tobytes_options_threaded_to_serializer_constructor_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Point(3, 4);
    var o := new JsonOptions(true, 3, false, false, 64);
    using var s := new JsonSerializer(o);
    p.Serialize(s);
    using var a := s.ToBytes();
    using var b := Json.ToBytes(p, o);
    var same := a.Length = b.Length;
    for var i in 0..<a.Length do
      if a[i] <> b[i] then
        same := false;
      end;
    end;
    Console.WriteLine(same);
    using var plain := Json.ToBytes(p);
    Console.WriteLine(plain.Length <> b.Length);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\n"));
}

// the `options` parameter name is usable as a named argument on the write and read members.
// Spec: stdlib 1 (optional-trailing/parameter names are API surface, spec 22.5); stdlib 2.15 (`options: JsonOptions` is the parameter's declared name on ToText/ToBytes/Parse), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_named_options_argument_is_api_surface_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Point(3, 4);
    var o := new JsonOptions(false, 2, false, true, 64);
    var t := Json.ToText(p, options := o);
    var q := Json.Parse<Point>(text := t, options := o);
    Console.WriteLine(q = p);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// Json.ToText of an enum is the quoted member identifier; Json.Parse reads it back.
// Spec: spec 9.8 (enum synthesized form writes the member's name as a string via WriteString); stdlib 2.15 JSON mapping (`WriteString`: a quoted JSON string), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_enum_is_quoted_member_name_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public enum Color: ISerializable, IDeserializable
  Red, Green, Blue;
end Color;

public class Program
  public static method Main()
    Console.WriteLine(Json.ToText(Color.Blue));
    var c := Json.Parse<Color>("\"Green\"");
    Console.WriteLine(c = Color.Green);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("\"Blue\"\nTrue\n"));
}

// Json.ToText / Json.Parse over a value-like choice.
// Spec: stdlib 2.15 ("value-type targets (records, enums, value-like choices - spec 9.8)"), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_choice_value_like_round_trip_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public choice Msg: ISerializable, IDeserializable
  Text(s: string),
  Empty;
end Msg;

public class Program
  public static method Main()
    var m := Msg.Text("hi");
    var back := Json.Parse<Msg>(Json.ToText(m));
    Console.WriteLine((case back of Text(var t) => t, Empty => "-"));
    var e := Json.Parse<Msg>(Json.ToText(Msg.Empty));
    Console.WriteLine((case e of Text(var t) => t, Empty => "-"));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("hi\n-\n"));
}

// ===========================================================================
// read family, one row per declared input form
// ===========================================================================

// Json.Parse<Point>(string) over a document with insignificant whitespace.
// Spec: stdlib 2.15 (`Parse<T>(text: string): T`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_string_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var q := Json.Parse<Point>("{ \"X\" : 3 , \"Y\" : 4 }");
    Console.WriteLine(q.X);
    Console.WriteLine(q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n4\n"));
}

// Json.Parse<Point>(string, JsonOptions).
// Spec: stdlib 2.15 (`Parse<T>(text: string, options: JsonOptions): T`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_string_options_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    var q := Json.Parse<Point>("{ \"X\" : 3 , \"Y\" : 4 }", o);
    Console.WriteLine(q.X);
    Console.WriteLine(q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n4\n"));
}

// Json.Parse<Point>(ReadOnlySpan<byte>).
// Spec: stdlib 2.15 (`Parse<T>(input: ReadOnlySpan<byte>): T`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_readonlyspan_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  // The UTF-8 bytes of `text`, as an OwningBuffer<byte> (-> ReadOnlySpan<byte>).
  static method Buf(text: string): owned OwningBuffer<byte>
    using var a := Encoding.UTF8.GetBytes(text);
    var b := new OwningBuffer<byte>(a.Count);
    for var i in 0..<a.Count do
      b[i] := a[i];
    end;
    return b;
  end Buf;

  public static method Main()
    using var buf := Buf("{ \"X\" : 3 , \"Y\" : 4 }");
    var q := Json.Parse<Point>(buf.AsReadOnlySpan());
    Console.WriteLine(q.X);
    Console.WriteLine(q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n4\n"));
}

// Json.Parse<Point>(ReadOnlySpan<byte>, JsonOptions).
// Spec: stdlib 2.15 (`Parse<T>(input: ReadOnlySpan<byte>, options: JsonOptions): T`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_readonlyspan_options_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  // The UTF-8 bytes of `text`, as an OwningBuffer<byte> (-> ReadOnlySpan<byte>).
  static method Buf(text: string): owned OwningBuffer<byte>
    using var a := Encoding.UTF8.GetBytes(text);
    var b := new OwningBuffer<byte>(a.Count);
    for var i in 0..<a.Count do
      b[i] := a[i];
    end;
    return b;
  end Buf;

  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    using var buf := Buf("{ \"X\" : 3 , \"Y\" : 4 }");
    var q := Json.Parse<Point>(buf.AsReadOnlySpan(), o);
    Console.WriteLine(q.X);
    Console.WriteLine(q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n4\n"));
}

// Json.Parse<Point>(ReadOnlyArraySpan<byte>).
// Spec: stdlib 2.15 (`Parse<T>(input: ReadOnlyArraySpan<byte>): T`; #1358 Array-world twin), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_readonlyarrayspan_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var arr := Encoding.UTF8.GetBytes("{ \"X\" : 3 , \"Y\" : 4 }");
    var q := Json.Parse<Point>(arr.AsReadOnlySpan());
    Console.WriteLine(q.X);
    Console.WriteLine(q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n4\n"));
}

// Json.Parse<Point>(ReadOnlyArraySpan<byte>, JsonOptions).
// Spec: stdlib 2.15 (`Parse<T>(input: ReadOnlyArraySpan<byte>, options: JsonOptions): T`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_readonlyarrayspan_options_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    using var arr := Encoding.UTF8.GetBytes("{ \"X\" : 3 , \"Y\" : 4 }");
    var q := Json.Parse<Point>(arr.AsReadOnlySpan(), o);
    Console.WriteLine(q.X);
    Console.WriteLine(q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n4\n"));
}

// Json.ParseOwned<Box>(string) returns an owned class instance.
// Spec: stdlib 2.15 (`ParseOwned<T>(text: string): owned T where T: class, IDeserializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_string_form_spec_2_15) {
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

public class Program
  public static method Main()
    using var b := Json.ParseOwned<Box>("{ \"V\" : 7 , \"Name\" : \"box\" }");
    Console.WriteLine(b.V);
    Console.WriteLine(b.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\nbox\n"));
}

// Json.ParseOwned<Box>(string, JsonOptions).
// Spec: stdlib 2.15 (`ParseOwned<T>(text: string, options: JsonOptions)`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_string_options_form_spec_2_15) {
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

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    using var b := Json.ParseOwned<Box>("{ \"V\" : 7 , \"Name\" : \"box\" }", o);
    Console.WriteLine(b.V);
    Console.WriteLine(b.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\nbox\n"));
}

// Json.ParseOwned<Box>(ReadOnlySpan<byte>).
// Spec: stdlib 2.15 (`ParseOwned<T>(input: ReadOnlySpan<byte>)`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_readonlyspan_form_spec_2_15) {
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

public class Program
  // The UTF-8 bytes of `text`, as an OwningBuffer<byte> (-> ReadOnlySpan<byte>).
  static method Buf(text: string): owned OwningBuffer<byte>
    using var a := Encoding.UTF8.GetBytes(text);
    var b := new OwningBuffer<byte>(a.Count);
    for var i in 0..<a.Count do
      b[i] := a[i];
    end;
    return b;
  end Buf;

  public static method Main()
    using var buf := Buf("{ \"V\" : 7 , \"Name\" : \"box\" }");
    using var b := Json.ParseOwned<Box>(buf.AsReadOnlySpan());
    Console.WriteLine(b.V);
    Console.WriteLine(b.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\nbox\n"));
}

// Json.ParseOwned<Box>(ReadOnlySpan<byte>, JsonOptions).
// Spec: stdlib 2.15 (`ParseOwned<T>(input: ReadOnlySpan<byte>, options: JsonOptions)`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_readonlyspan_options_form_spec_2_15) {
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

public class Program
  // The UTF-8 bytes of `text`, as an OwningBuffer<byte> (-> ReadOnlySpan<byte>).
  static method Buf(text: string): owned OwningBuffer<byte>
    using var a := Encoding.UTF8.GetBytes(text);
    var b := new OwningBuffer<byte>(a.Count);
    for var i in 0..<a.Count do
      b[i] := a[i];
    end;
    return b;
  end Buf;

  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    using var buf := Buf("{ \"V\" : 7 , \"Name\" : \"box\" }");
    using var b := Json.ParseOwned<Box>(buf.AsReadOnlySpan(), o);
    Console.WriteLine(b.V);
    Console.WriteLine(b.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\nbox\n"));
}

// Json.ParseOwned<Box>(ReadOnlyArraySpan<byte>).
// Spec: stdlib 2.15 (`ParseOwned<T>(input: ReadOnlyArraySpan<byte>)`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_readonlyarrayspan_form_spec_2_15) {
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

public class Program
  public static method Main()
    using var arr := Encoding.UTF8.GetBytes("{ \"V\" : 7 , \"Name\" : \"box\" }");
    using var b := Json.ParseOwned<Box>(arr.AsReadOnlySpan());
    Console.WriteLine(b.V);
    Console.WriteLine(b.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\nbox\n"));
}

// Json.ParseOwned<Box>(ReadOnlyArraySpan<byte>, JsonOptions).
// Spec: stdlib 2.15 (`ParseOwned<T>(input: ReadOnlyArraySpan<byte>, options: JsonOptions)`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_readonlyarrayspan_options_form_spec_2_15) {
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

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    using var arr := Encoding.UTF8.GetBytes("{ \"V\" : 7 , \"Name\" : \"box\" }");
    using var b := Json.ParseOwned<Box>(arr.AsReadOnlySpan(), o);
    Console.WriteLine(b.V);
    Console.WriteLine(b.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\nbox\n"));
}

// ===========================================================================
// the Binary facade
// ===========================================================================

// Binary.ToBytes equals the hand-driven BinarySerializer.ToBytes() bytes.
// Spec: stdlib 2.15 (`Binary.ToBytes<T>(value): owned OwningBuffer<byte>`; byte-identical to the BinarySerializer sequence), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_tobytes_byte_identical_to_agent_sequence_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Person("Zoe", 30, true);
    using var s := new BinarySerializer();
    p.Serialize(s);
    using var a := s.ToBytes();
    using var b := Binary.ToBytes(p);
    var same := a.Length = b.Length;
    for var i in 0..<a.Length do
      if a[i] <> b[i] then
        same := false;
      end;
    end;
    Console.WriteLine(same);
    Console.WriteLine(b.Length > 0);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\n"));
}

// Binary.ToBytes then Binary.Parse<Person>(ReadOnlySpan<byte>) round-trips a record.
// Spec: stdlib 2.15 (`Binary.Parse<T>(input: ReadOnlySpan<byte>, ignoreUnknownFields: bool := false): T`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_readonlyspan_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Person("Zoe", 30, true);
    using var blob := Binary.ToBytes(p);
    var q := Binary.Parse<Person>(blob.AsReadOnlySpan());
    Console.WriteLine(q.Name);
    Console.WriteLine(q.Age);
    Console.WriteLine(q = p);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("Zoe\n30\nTrue\n"));
}

// Binary.Parse<Person>(ReadOnlyArraySpan<byte>).
// Spec: stdlib 2.15 (`Binary.Parse<T>(input: ReadOnlyArraySpan<byte>, ignoreUnknownFields: bool := false): T`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_readonlyarrayspan_form_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    var p := new Person("Zoe", 30, true);
    using var blob := Binary.ToBytes(p);
    using var arr := Arr(blob.AsReadOnlySpan());
    var q := Binary.Parse<Person>(arr.AsReadOnlySpan());
    Console.WriteLine(q = p);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// Binary.ParseOwned<Box>(ReadOnlySpan<byte>) returns an owned class instance.
// Spec: stdlib 2.15 (`Binary.ParseOwned<T>(input: ReadOnlySpan<byte>, ignoreUnknownFields: bool := false): owned T where T: class, IDeserializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_readonlyspan_form_spec_2_15) {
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

public class Program
  public static method Main()
    using var src := new Box(7, "box");
    using var blob := Binary.ToBytes(src);
    using var b := Binary.ParseOwned<Box>(blob.AsReadOnlySpan());
    Console.WriteLine(b.V);
    Console.WriteLine(b.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\nbox\n"));
}

// Binary.ParseOwned<Box>(ReadOnlyArraySpan<byte>).
// Spec: stdlib 2.15 (`Binary.ParseOwned<T>(input: ReadOnlyArraySpan<byte>, ignoreUnknownFields: bool := false)`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_readonlyarrayspan_form_spec_2_15) {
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

public class Program
  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    using var src := new Box(7, "box");
    using var blob := Binary.ToBytes(src);
    using var arr := Arr(blob.AsReadOnlySpan());
    using var b := Binary.ParseOwned<Box>(arr.AsReadOnlySpan());
    Console.WriteLine(b.V);
    Console.WriteLine(b.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\nbox\n"));
}

// a hand-driven BinaryDeserializer reads what Binary.ToBytes wrote, and the facade reads what the agent wrote.
// Spec: stdlib 2.15 (facade members are defined as the agent sequence; the bytes are the BinarySerializer's), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_agent_decodes_facade_bytes_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Person("Zoe", 30, true);
    using var blob := Binary.ToBytes(p);
    using var d := new BinaryDeserializer(blob.AsReadOnlySpan());
    var viaAgent := Person.Deserialize(d);
    Console.WriteLine(viaAgent = p);
    using var s := new BinarySerializer();
    p.Serialize(s);
    using var agentBlob := s.ToBytes();
    var viaFacade := Binary.Parse<Person>(agentBlob.AsReadOnlySpan());
    Console.WriteLine(viaFacade = p);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\n"));
}

// Binary.ToBytes / Binary.Parse round-trip NaN and both infinities.
// Spec: stdlib 2.15 Binary mapping ("Non-finite floats round-trip exactly (IEEE 754 bit patterns)"), contrasted with the JSON write path, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_non_finite_floats_round_trip_exactly_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Reading(F: double): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var a := Binary.ToBytes(new Reading(Double.NaN));
    using var b := Binary.ToBytes(new Reading(Double.PositiveInfinity));
    using var c := Binary.ToBytes(new Reading(Double.NegativeInfinity));
    Console.WriteLine(Double.IsNaN(Binary.Parse<Reading>(a.AsReadOnlySpan()).F));
    Console.WriteLine(Double.IsPositiveInfinity(Binary.Parse<Reading>(b.AsReadOnlySpan()).F));
    Console.WriteLine(Double.IsNegativeInfinity(Binary.Parse<Reading>(c.AsReadOnlySpan()).F));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\n"));
}

// ===========================================================================
// admitted shapes, both formats
// ===========================================================================

// Json round-trips int/long/ulong/double/decimal/bool/string/char components.
// Spec: spec 9.8 (admissible components: primitives, string, char); stdlib 2.15 JSON mapping, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_round_trip_every_primitive_component_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Scalars(
  I: int, L: long, U: ulong, F: double, D: decimal, B: bool, S: string, C: char
): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var v := new Scalars(-5, 9223372036854775807, 18446744073709551615, 2.5, 1234567890.123456789m, true, "hi", 'z');
    var q := Json.Parse<Scalars>(Json.ToText(v));
    Console.WriteLine(q.I);
    Console.WriteLine(q.L);
    Console.WriteLine(q.U);
    Console.WriteLine(q.F);
    Console.WriteLine(q.D);
    Console.WriteLine(q.B);
    Console.WriteLine(q.S);
    Console.WriteLine(q.C);
    Console.WriteLine(q = v);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("-5\n9223372036854775807\n18446744073709551615\n2.5\n1234567890.123456789\nTrue\nhi\nz\nTrue\n"));
}

// Binary round-trips int/long/ulong/double/decimal/bool/string/char components.
// Spec: spec 9.8 (admissible components); stdlib 2.15 Binary mapping, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_round_trip_every_primitive_component_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Scalars(
  I: int, L: long, U: ulong, F: double, D: decimal, B: bool, S: string, C: char
): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var v := new Scalars(-5, 9223372036854775807, 18446744073709551615, 2.5, 1234567890.123456789m, true, "hi", 'z');
    using var blob := Binary.ToBytes(v);
    var q := Binary.Parse<Scalars>(blob.AsReadOnlySpan());
    Console.WriteLine(q.I);
    Console.WriteLine(q.L);
    Console.WriteLine(q.U);
    Console.WriteLine(q.F);
    Console.WriteLine(q.D);
    Console.WriteLine(q.B);
    Console.WriteLine(q.S);
    Console.WriteLine(q.C);
    Console.WriteLine(q = v);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("-5\n9223372036854775807\n18446744073709551615\n2.5\n1234567890.123456789\nTrue\nhi\nz\nTrue\n"));
}

// Json round-trips non-ASCII code points (BMP and astral) and escaped characters.
// Spec: stdlib 2.15 JSON mapping (`WriteString`: a quoted, escaped JSON string); spec 4.6 per-string width (code points), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_round_trip_non_ascii_and_escaped_strings_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var v := new Person("Zoë 日本語 😀 \"q\" \\ \n\t", 41, false);
    var q := Json.Parse<Person>(Json.ToText(v));
    Console.WriteLine(q.Name = v.Name);
    Console.WriteLine(q.Name.Length = v.Name.Length);
    Console.WriteLine(q.Name);
    using var blob := Json.ToBytes(v);
    Console.WriteLine(Json.Parse<Person>(blob.AsReadOnlySpan()) = v);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nZoë 日本語 😀 \"q\" \\ \n\t\nTrue\n"));
}

// Binary round-trips non-ASCII code points (BMP and astral) and control characters.
// Spec: spec 4.6 per-string width; stdlib 2.15 Binary mapping (length-prefixed), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_round_trip_non_ascii_and_escaped_strings_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var v := new Person("Zoë 日本語 😀 \"q\" \\ \n\t", 41, false);
    using var blob := Binary.ToBytes(v);
    var q := Binary.Parse<Person>(blob.AsReadOnlySpan());
    Console.WriteLine(q.Name = v.Name);
    Console.WriteLine(q.Name.Length = v.Name.Length);
    Console.WriteLine(q = v);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\n"));
}

// Json round-trips a record holding a record and an enum.
// Spec: spec 9.8 (nested serialization-eligible record, enum component), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_round_trip_nested_record_and_enum_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public enum Color: ISerializable, IDeserializable
  Red, Green, Blue;
end Color;

public record Inner(V: int, Tag: string): ISerializable, IDeserializable;

public record Outer(Name: string, Inner: Inner, Mode: Color): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var v := new Outer("o", new Inner(5, "t"), Color.Blue);
    var q := Json.Parse<Outer>(Json.ToText(v));
    Console.WriteLine(q.Name);
    Console.WriteLine(q.Inner.V);
    Console.WriteLine(q.Inner.Tag);
    Console.WriteLine(q.Mode = Color.Blue);
    Console.WriteLine(q = v);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("o\n5\nt\nTrue\nTrue\n"));
}

// Binary round-trips a record holding a record and an enum.
// Spec: spec 9.8 (nested record, enum component), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_round_trip_nested_record_and_enum_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public enum Color: ISerializable, IDeserializable
  Red, Green, Blue;
end Color;

public record Inner(V: int, Tag: string): ISerializable, IDeserializable;

public record Outer(Name: string, Inner: Inner, Mode: Color): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var v := new Outer("o", new Inner(5, "t"), Color.Blue);
    using var blob := Binary.ToBytes(v);
    var q := Binary.Parse<Outer>(blob.AsReadOnlySpan());
    Console.WriteLine(q.Name);
    Console.WriteLine(q.Inner.V);
    Console.WriteLine(q.Inner.Tag);
    Console.WriteLine(q.Mode = Color.Blue);
    Console.WriteLine(q = v);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("o\n5\nt\nTrue\nTrue\n"));
}

// Json round-trips present and null nullable components.
// Spec: spec 9.8 (a nullable `T?` component is encoded as the value or WriteNull/TryReadNull); stdlib 2.15 JSON mapping (`null`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_round_trip_nullable_components_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Maybe(A: int, B: string?, C: int?): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var full := new Maybe(1, "s", 9);
    var none := new Maybe(2, null, null);
    var qf := Json.Parse<Maybe>(Json.ToText(full));
    var qn := Json.Parse<Maybe>(Json.ToText(none));
    Console.WriteLine(qf = full);
    Console.WriteLine(qn = none);
    Console.WriteLine(qn.B = null);
    Console.WriteLine(qn.C = null);
    Console.WriteLine(qf.C ?? -1);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\nTrue\n9\n"));
}

// Binary round-trips present and null nullable components.
// Spec: spec 9.8 (nullable component), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_round_trip_nullable_components_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Maybe(A: int, B: string?, C: int?): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var bf := Binary.ToBytes(new Maybe(1, "s", 9));
    using var bn := Binary.ToBytes(new Maybe(2, null, null));
    var full := new Maybe(1, "s", 9);
    var none := new Maybe(2, null, null);
    var qf := Binary.Parse<Maybe>(bf.AsReadOnlySpan());
    var qn := Binary.Parse<Maybe>(bn.AsReadOnlySpan());
    Console.WriteLine(qf = full);
    Console.WriteLine(qn = none);
    Console.WriteLine(qn.B = null);
    Console.WriteLine(qn.C = null);
    Console.WriteLine(qf.C ?? -1);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\nTrue\n9\n"));
}

// Json honours serialized rename and skip through the facade.
// Spec: stdlib 2.14 / spec 9.8 (`serialized "<name>"` renames the wire field; `serialized skip` omits the component on write and reads it as its default), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_round_trip_serialized_rename_and_skip_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Account(
  Id: int,
  FirstName: string        serialized "first_name",
  Secret: int              serialized skip,
  LastSeen: string?        serialized "last_seen" optional
): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var a := new Account(1, "Ann", 99, null);
    var t := Json.ToText(a);
    Console.WriteLine(t.Contains("first_name"));
    Console.WriteLine(t.Contains("FirstName"));
    Console.WriteLine(t.Contains("Secret"));
    var q := Json.Parse<Account>(t);
    Console.WriteLine(q.FirstName);
    Console.WriteLine(q.Secret);
    Console.WriteLine(q.LastSeen = null);
    var withSeen := Json.ToText(new Account(2, "Bo", 5, "monday"));
    Console.WriteLine(withSeen.Contains("last_seen"));
    Console.WriteLine(Json.Parse<Account>(withSeen).LastSeen ?? "-");
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nFalse\nFalse\nAnn\n0\nTrue\nTrue\nmonday\n"));
}

// a null `serialized optional` component is omitted from Json.ToText and a missing one reads as null.
// Spec: spec 9.8 (`serialized optional`: "On write, if the component is a nullable `T?` whose value is null, the field is omitted (rather than written as `WriteNull`)"; on read a missing field yields null), v0.360.
// Also depends on an AGENT-level behaviour: JsonSerializer on r30-c1 writes `"last_seen":null` for a null `serialized optional` component instead of omitting the field (observed output {"Id":1,"first_name":"Ann","last_seen":null}), so this row stays RED after the facade lands until the agent omits the field (spec 9.8).
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_serialized_optional_null_field_omitted_on_write_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Account(
  Id: int,
  FirstName: string        serialized "first_name",
  Secret: int              serialized skip,
  LastSeen: string?        serialized "last_seen" optional
): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var t := Json.ToText(new Account(1, "Ann", 99, null));
    Console.WriteLine(t.Contains("last_seen"));
    Console.WriteLine(Json.Parse<Account>(t).LastSeen = null);
    Console.WriteLine(Json.Parse<Account>("{\"Id\": 3, \"first_name\": \"Cy\"}").LastSeen = null);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("False\nTrue\nTrue\n"));
}

// Json.ParseOwned reconstructs a class with an owned class child.
// Spec: stdlib 2.14 (class synthesis: `owned` fields are owning edges); stdlib 2.15 `ParseOwned<T>`, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_round_trip_class_tree_owned_child_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  public static method Main()
    using var t := new Trunk(4, new Leaf("leaf"));
    var text := Json.ToText(t);
    using var u := Json.ParseOwned<Trunk>(text);
    Console.WriteLine(u.Id);
    Console.WriteLine(u.Child.Label);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\nleaf\n"));
}

// Binary.ParseOwned reconstructs a class with an owned class child.
// Spec: stdlib 2.14 (class synthesis); stdlib 2.15 `Binary.ParseOwned<T>`, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_round_trip_class_tree_owned_child_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  public static method Main()
    using var t := new Trunk(4, new Leaf("leaf"));
    using var blob := Binary.ToBytes(t);
    using var u := Binary.ParseOwned<Trunk>(blob.AsReadOnlySpan());
    Console.WriteLine(u.Id);
    Console.WriteLine(u.Child.Label);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\nleaf\n"));
}

// Json.ParseOwned reconstructs a class owning an Array<string>.
// Spec: spec 9.8 (a standard sequence collection of admissible elements, class components only); stdlib 2.15, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_round_trip_class_with_owned_collection_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Bag(id: int, owned tags: Array<string>): ISerializable, IDeserializable
  public owned Tags: Array<string> := tags;
  public property Id: int => id;
end Bag;

public class Program
  public static method Main()
    using var b := new Bag(7, new Array<string>());
    b.Tags.Add("alpha");
    b.Tags.Add("beta");
    using var c := Json.ParseOwned<Bag>(Json.ToText(b));
    Console.WriteLine(c.Id);
    Console.WriteLine(c.Tags.Count);
    Console.WriteLine(c.Tags[0]);
    Console.WriteLine(c.Tags[1]);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n2\nalpha\nbeta\n"));
}

// Binary.ParseOwned reconstructs a class owning an Array<string>.
// Spec: spec 9.8 (collection component); stdlib 2.15, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_round_trip_class_with_owned_collection_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Bag(id: int, owned tags: Array<string>): ISerializable, IDeserializable
  public owned Tags: Array<string> := tags;
  public property Id: int => id;
end Bag;

public class Program
  public static method Main()
    using var b := new Bag(7, new Array<string>());
    b.Tags.Add("alpha");
    b.Tags.Add("beta");
    using var blob := Binary.ToBytes(b);
    using var c := Binary.ParseOwned<Bag>(blob.AsReadOnlySpan());
    Console.WriteLine(c.Id);
    Console.WriteLine(c.Tags.Count);
    Console.WriteLine(c.Tags[0]);
    Console.WriteLine(c.Tags[1]);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n2\nalpha\nbeta\n"));
}

// the Order class from stdlib 2.14 round-trips through Json.ToText / ParseOwned and re-encodes via Binary.
// Spec: stdlib 2.14 `Order` example (owned customer + `owned lines: OwningArray<LineItem>`) driven through the 2.15 facade `Reencode` example (ParseOwned then Binary.ToBytes), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_round_trip_order_example_with_owning_array_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Customer: ISerializable, IDeserializable
  public property Name: string;

  public constructor(name: string)
    Name := name;
  end constructor;
end Customer;

public class LineItem: ISerializable, IDeserializable
  public property Sku: string;
  public property Qty: int;

  public constructor(sku: string, qty: int)
    Sku := sku;
    Qty := qty;
  end constructor;
end LineItem;

public class Order(id: int, owned customer: Customer,
                   owned lines: OwningArray<LineItem>): ISerializable, IDeserializable
  public owned Customer: Customer := customer;
  public owned Lines: OwningArray<LineItem> := lines;
  public property Id: int => id;
end Order;

public class Program
  public static method Main()
    var lines := new OwningArray<LineItem>();
    lines.Add(new LineItem("a-1", 2));
    lines.Add(new LineItem("b-2", 5));
    using var order := new Order(11, new Customer("ann"), move lines);
    var text := Json.ToText(order);
    using var again := Json.ParseOwned<Order>(text);
    Console.WriteLine(again.Id);
    Console.WriteLine(again.Customer.Name);
    Console.WriteLine(again.Lines.Count);
    Console.WriteLine(again.Lines[1].Sku);
    using var blob := Binary.ToBytes(again);
    using var third := Binary.ParseOwned<Order>(blob.AsReadOnlySpan());
    Console.WriteLine(third.Lines[0].Qty);
    Console.WriteLine(Json.ToText(third) = text);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("11\nann\n2\nb-2\n2\nTrue\n"));
}

// a class whose borrowing field aliases its owned child writes a $ref and reads back as an alias.
// Spec: stdlib 2.15 JSON mapping (identity tokens: `$id` first-occurrence tag, `{"$ref": n}` back-reference for a borrowing field); spec 9.8 class graph synthesis, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_hub_graph_identity_written_as_ref_and_preserved_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Slot: ISerializable, IDeserializable
  public property Name: string;

  public constructor(name: string)
    Name := name;
  end constructor;
end Slot;

public class Hub: ISerializable, IDeserializable
  public owned Target: Slot;
  public Alias: Slot?;

  public constructor(owned target: Slot, alias: Slot?)
    Target := target;
    Alias := alias;
  end constructor;

  public constructor(owned target: Slot)
    Target := target;
    Alias := Target;
  end constructor;
end Hub;

public class Program
  public static method Main()
    using var hub := new Hub(new Slot("alpha"));
    var text := Json.ToText(hub);
    Console.WriteLine(text.Contains("$ref"));
    using var back := Json.ParseOwned<Hub>(text);
    Console.WriteLine(back.Target.Name);
    Console.WriteLine(back.Alias?.Name ?? "-");
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nalpha\nalpha\n"));
}

// Binary.ParseOwned reads back a borrowing alias of an owned child.
// Spec: spec 9.8 class graph synthesis (a plain borrowing back-edge is supplied as a constructor argument from the identity table); stdlib 2.15 Binary mapping, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_hub_graph_alias_preserved_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Slot: ISerializable, IDeserializable
  public property Name: string;

  public constructor(name: string)
    Name := name;
  end constructor;
end Slot;

public class Hub: ISerializable, IDeserializable
  public owned Target: Slot;
  public Alias: Slot?;

  public constructor(owned target: Slot, alias: Slot?)
    Target := target;
    Alias := alias;
  end constructor;

  public constructor(owned target: Slot)
    Target := target;
    Alias := Target;
  end constructor;
end Hub;

public class Program
  public static method Main()
    using var hub := new Hub(new Slot("alpha"));
    using var blob := Binary.ToBytes(hub);
    using var back := Binary.ParseOwned<Hub>(blob.AsReadOnlySpan());
    Console.WriteLine(back.Target.Name);
    Console.WriteLine(back.Alias?.Name ?? "-");
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("alpha\nalpha\n"));
}

// the SavePoint/LoadPoint pair restated through the facade, as written in the spec.
// Spec: stdlib 2.15 facade examples (`SavePoint` returns `Json.ToBytes(p)`; `LoadPoint(bytes: ReadOnlySpan<byte>)` returns `Json.Parse<Point>(bytes)`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_save_point_load_point_example_verbatim_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  // stdlib 2.15 facade example, verbatim bodies.
  static method SavePoint(p: Point): owned OwningBuffer<byte>
    return Json.ToBytes(p);
  end SavePoint;

  static method LoadPoint(bytes: ReadOnlySpan<byte>): Point
    return Json.Parse<Point>(bytes);
  end LoadPoint;

  public static method Main()
    using var saved := SavePoint(new Point(3, 4));
    var loaded := LoadPoint(saved.AsReadOnlySpan());
    Console.WriteLine(loaded.X);
    Console.WriteLine(loaded.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n4\n"));
}

// ===========================================================================
// faults delegated to the agent sequence
// ===========================================================================

// malformed text, an empty document and truncated text all raise SerializationException.
// Spec: stdlib 2.15 Errors / Facade faults (malformed input raises SerializationException); corpus l2_15_0004, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_malformed_input_raises_serialization_exception_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var q := Json.Parse<Point>("not json");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<Point>("");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<Point>("{\"X\": 3, \"Y\"");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\ncaught\ncaught\n"));
}

// a string where an int is expected raises SerializationException.
// Spec: stdlib 2.15 Errors (a ReadInt when the next token is a string raises SerializationException), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_type_mismatch_raises_serialization_exception_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var q := Json.Parse<Point>("{\"X\": \"bad\", \"Y\": 4}");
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

// the JSON number-grammar faults surface through the facade.
// Spec: stdlib 2.15 JSON mapping table (ReadInt on a fraction/exponent; ReadDecimal on an exponent; ReadFloat of 1e999 raise SerializationException; malformed spellings `.5`, `007`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_number_grammar_faults_through_facade_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record IntBox(N: int): ISerializable, IDeserializable;

public record FloatBox(F: double): ISerializable, IDeserializable;

public record DecBox(D: decimal): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var q := Json.Parse<IntBox>("{\"N\": 5.0}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<IntBox>("{\"N\": 1e3}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<IntBox>("{\"N\": 9223372036854775808}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<DecBox>("{\"D\": 1e3}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<FloatBox>("{\"F\": 1e999}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<FloatBox>("{\"F\": .5}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<IntBox>("{\"N\": 007}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\ncaught\ncaught\ncaught\ncaught\ncaught\ncaught\n"));
}

// 300 into a byte component raises SerializationException through the facade.
// Spec: stdlib 2.15 JSON mapping (an integer component narrower than the read checks its own range, spec 9.8), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_narrow_integer_component_range_checked_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Narrow(B: byte): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var q := Json.Parse<Narrow>("{\"B\": 300}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    Console.WriteLine(Json.Parse<Narrow>("{\"B\": 255}").B);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\n255\n"));
}

// an unregistered enum member name raises SerializationException through the facade.
// Spec: spec 9.8 (an encoded name matching no declared member raises SerializationException on read), v0.360.
// Also depends on an AGENT-level behaviour: the JSON enum read does not fault on an unregistered member name on r30-c1 (JsonDeserializer over "Purple" into Color returns without a fault), so this row stays RED after the facade lands until the agent path faults (spec 9.8, #8078 family).
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_unknown_enum_name_raises_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public enum Color: ISerializable, IDeserializable
  Red, Green, Blue;
end Color;

public class Program
  public static method Main()
    try
      var c := Json.Parse<Color>("\"Purple\"");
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

// a three-level document exceeds MaxDepth := 1 but reads under the default.
// Spec: stdlib 2.15 (`MaxDepth` nesting guard, 64 with no options; depth-limit violations raise SerializationException), v0.360.
// Also depends on an AGENT-level behaviour: JsonDeserializer does not enforce JsonOptions.MaxDepth on r30-c1 (a 3-level document read with MaxDepth := 1, and with MaxDepth := 0, reads without a fault), so this row stays RED after the facade lands until the agent enforces the depth guard (stdlib 2.15 Errors).
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_max_depth_option_enforced_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record L3(V: int): ISerializable, IDeserializable;

public record L2(In: L3): ISerializable, IDeserializable;

public record L1(In: L2): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var doc := "{\"In\": {\"In\": {\"V\": 9}}}";
    Console.WriteLine(Json.Parse<L1>(doc).In.In.V);
    var tight := new JsonOptions(false, 2, false, false, 1);
    try
      var q := Json.Parse<L1>(doc, tight);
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

// an unknown field raises by default and is skipped (nested values included) under IgnoreUnknownFields.
// Spec: stdlib 2.15 Unknown-field policy (strict default; `JsonOptions.IgnoreUnknownFields` skips, including nested structure via SkipValue); corpus l2_15_0005, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_unknown_field_strict_by_default_and_lenient_by_option_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var doc := "{\"X\": 1, \"Z\": {\"a\": [1, 2, {\"b\": null}]}, \"Y\": 2}";
    try
      var q := Json.Parse<Point>(doc);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    var lenient := new JsonOptions(false, 2, false, true, 64);
    var ok := Json.Parse<Point>(doc, lenient);
    Console.WriteLine(ok.X);
    Console.WriteLine(ok.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\n1\n2\n"));
}

// IgnoreUnknownFields leaves a missing field, a duplicate and a type mismatch as errors.
// Spec: stdlib 2.15 Unknown-field policy ("missing required fields, duplicates, and type mismatches remain unconditional errors regardless of the setting"), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_ignore_unknown_fields_does_not_excuse_missing_duplicate_or_mismatch_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var lenient := new JsonOptions(false, 2, false, true, 64);
    try
      var q := Json.Parse<Point>("{\"X\": 1}", lenient);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<Point>("{\"X\": 1, \"X\": 2, \"Y\": 3}", lenient);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<Point>("{\"X\": \"s\", \"Y\": 3}", lenient);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\ncaught\ncaught\n"));
}

// a trailing comma raises by default and is accepted under AllowTrailingCommas.
// Spec: stdlib 2.15 (`AllowTrailingCommas`: deserializer leniency, false with no options), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_allow_trailing_commas_option_threaded_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var doc := "{\"X\": 1, \"Y\": 2,}";
    try
      var q := Json.Parse<Point>(doc);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    var o := new JsonOptions(false, 2, true, false, 64);
    Console.WriteLine(Json.Parse<Point>(doc, o).Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\n2\n"));
}

// Indented := true does not change what a read accepts or returns.
// Spec: stdlib 2.15 (`Indented`: "pretty-print (serializer); ignored on read"), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_indented_option_ignored_on_read_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var o := new JsonOptions(true, 4, false, false, 64);
    var q := Json.Parse<Point>("{\"X\": 3, \"Y\": 4}", o);
    Console.WriteLine(q.X + q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

// Json.ToText and Json.ToBytes of a non-finite double raise SerializationException; a finite one writes.
// Spec: stdlib 2.15 JSON mapping (`WriteFloat`: NaN and +-Infinity raise SerializationException); Facade faults (the JSON write path's non-finite floats), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_non_finite_float_raises_serialization_exception_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Reading(F: double): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var t := Json.ToText(new Reading(Double.NaN));
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var t := Json.ToText(new Reading(Double.PositiveInfinity));
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var t := Json.ToText(new Reading(Double.NegativeInfinity));
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      using var b := Json.ToBytes(new Reading(Double.NaN));
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    Console.WriteLine(Json.Parse<Reading>(Json.ToText(new Reading(1.5))).F);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\ncaught\ncaught\ncaught\n1.5\n"));
}

// 1e999 raises and 1e-400 reads as zero through the facade.
// Spec: stdlib 2.15 JSON mapping (`ReadFloat`: a number that rounds to non-finite raises; one that rounds to zero is in range: `1e-400` reads as 0), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_out_of_range_float_raises_and_subnormal_reads_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record IntBox(N: int): ISerializable, IDeserializable;

public record FloatBox(F: double): ISerializable, IDeserializable;

public record DecBox(D: decimal): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var q := Json.Parse<FloatBox>("{\"F\": -1e999}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    Console.WriteLine(Json.Parse<FloatBox>("{\"F\": 1e-400}").F = 0.0);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\nTrue\n"));
}

// a JSON read fault carries Line and Column and a null Offset.
// Spec: stdlib 2.15 Errors (`SerializationException` locates the fault: Line/Column for JSON, Offset null); corpus l2_15_0004, v0.360.
// Also depends on #2337 (SerializationException.Offset/Line/Column are declared but not implemented on r30-c1).
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_fault_location_is_line_column_with_null_offset_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var q := Json.Parse<Point>("{\n  \"X\": \"bad\"\n}");
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => do
        Console.WriteLine(e.Offset = null);
        Console.WriteLine(e.Line = 2);
        Console.WriteLine(e.Column <> null);
      end
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\n"));
}

// a binary read fault carries an Offset and null Line and Column.
// Spec: stdlib 2.15 Errors (Offset for the binary format; Line/Column null), v0.360.
// Also depends on #2337 (SerializationException.Offset/Line/Column are declared but not implemented on r30-c1).
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_fault_location_is_offset_with_null_line_column_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  // `src` followed by one extra byte.
  static method Plus(src: ReadOnlySpan<byte>, extra: byte): owned OwningBuffer<byte>
    var b := new OwningBuffer<byte>(src.Length + 1);
    for var i in 0..<src.Length do
      b[i] := src[i];
    end;
    b[src.Length] := extra;
    return b;
  end Plus;

  public static method Main()
    using var blob := Binary.ToBytes(new Person("Zoe", 30, true));
    using var cut := new OwningBuffer<byte>(blob.Length - 2);
    for var i in 0..<cut.Length do
      cut[i] := blob[i];
    end;
    try
      var q := Binary.Parse<Person>(cut.AsReadOnlySpan());
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => do
        Console.WriteLine(e.Offset <> null);
        Console.WriteLine(e.Line = null);
        Console.WriteLine(e.Column = null);
      end
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\n"));
}

// the non-finite-float write fault carries no location.
// Spec: stdlib 2.15 Errors ("all three are null on an instance raised by the write side (e.g. the JSON non-finite-float rule)"), v0.360.
// Also depends on #2337 (SerializationException.Offset/Line/Column are declared but not implemented on r30-c1).
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_write_fault_has_null_offset_line_column_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Reading(F: double): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var t := Json.ToText(new Reading(Double.NaN));
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => do
        Console.WriteLine(e.Offset = null);
        Console.WriteLine(e.Line = null);
        Console.WriteLine(e.Column = null);
      end
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\nTrue\n"));
}

// the document-exhaustion fault of a JSON read has a null Offset.
// Spec: stdlib 2.15 Facade faults + Errors (the exhaustion fault is a JSON read fault: Offset is the binary format's property, null for JSON), v0.360.
// Also depends on #2337 (SerializationException.Offset/Line/Column are declared but not implemented on r30-c1).
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_exhaustion_fault_has_null_offset_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var q := Json.Parse<Point>("{\"X\": 3, \"Y\": 4} 7");
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => Console.WriteLine(e.Offset = null)
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\n"));
}

// ===========================================================================
// the document-exhaustion assertion
// ===========================================================================

// Json.Parse (string) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_string_form_asserts_document_exhaustion_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var good := "{\"X\": 3, \"Y\": 4}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    var q := Json.Parse<Point>(ws);
    Console.WriteLine(q.X + q.Y);
    try
      var q := Json.Parse<Point>(bad);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.Parse (string, options) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_string_options_form_asserts_document_exhaustion_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    var good := "{\"X\": 3, \"Y\": 4}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    var q := Json.Parse<Point>(ws, o);
    Console.WriteLine(q.X + q.Y);
    try
      var q := Json.Parse<Point>(bad, o);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.Parse (span) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_span_form_asserts_document_exhaustion_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  // The UTF-8 bytes of `text`, as an OwningBuffer<byte> (-> ReadOnlySpan<byte>).
  static method Buf(text: string): owned OwningBuffer<byte>
    using var a := Encoding.UTF8.GetBytes(text);
    var b := new OwningBuffer<byte>(a.Count);
    for var i in 0..<a.Count do
      b[i] := a[i];
    end;
    return b;
  end Buf;

  public static method Main()
    var good := "{\"X\": 3, \"Y\": 4}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var bufWs := Buf(ws);
    using var bufBad := Buf(bad);
    var q := Json.Parse<Point>(bufWs.AsReadOnlySpan());
    Console.WriteLine(q.X + q.Y);
    try
      var q := Json.Parse<Point>(bufBad.AsReadOnlySpan());
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.Parse (span, options) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_span_options_form_asserts_document_exhaustion_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  // The UTF-8 bytes of `text`, as an OwningBuffer<byte> (-> ReadOnlySpan<byte>).
  static method Buf(text: string): owned OwningBuffer<byte>
    using var a := Encoding.UTF8.GetBytes(text);
    var b := new OwningBuffer<byte>(a.Count);
    for var i in 0..<a.Count do
      b[i] := a[i];
    end;
    return b;
  end Buf;

  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    var good := "{\"X\": 3, \"Y\": 4}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var bufWs := Buf(ws);
    using var bufBad := Buf(bad);
    var q := Json.Parse<Point>(bufWs.AsReadOnlySpan(), o);
    Console.WriteLine(q.X + q.Y);
    try
      var q := Json.Parse<Point>(bufBad.AsReadOnlySpan(), o);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.Parse (arrayspan) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_arrayspan_form_asserts_document_exhaustion_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var good := "{\"X\": 3, \"Y\": 4}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var arrWs := Encoding.UTF8.GetBytes(ws);
    using var arrBad := Encoding.UTF8.GetBytes(bad);
    var q := Json.Parse<Point>(arrWs.AsReadOnlySpan());
    Console.WriteLine(q.X + q.Y);
    try
      var q := Json.Parse<Point>(arrBad.AsReadOnlySpan());
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.Parse (arrayspan, options) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_arrayspan_options_form_asserts_document_exhaustion_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    var good := "{\"X\": 3, \"Y\": 4}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var arrWs := Encoding.UTF8.GetBytes(ws);
    using var arrBad := Encoding.UTF8.GetBytes(bad);
    var q := Json.Parse<Point>(arrWs.AsReadOnlySpan(), o);
    Console.WriteLine(q.X + q.Y);
    try
      var q := Json.Parse<Point>(arrBad.AsReadOnlySpan(), o);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.ParseOwned (string) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_string_form_asserts_document_exhaustion_spec_2_15) {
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

public class Program
  public static method Main()
    var good := "{\"V\": 7, \"Name\": \"box\"}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var q := Json.ParseOwned<Box>(ws);
    Console.WriteLine(q.V);
    try
      using var q := Json.ParseOwned<Box>(bad);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.ParseOwned (string, options) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_string_options_form_asserts_document_exhaustion_spec_2_15) {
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

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    var good := "{\"V\": 7, \"Name\": \"box\"}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var q := Json.ParseOwned<Box>(ws, o);
    Console.WriteLine(q.V);
    try
      using var q := Json.ParseOwned<Box>(bad, o);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.ParseOwned (span) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_span_form_asserts_document_exhaustion_spec_2_15) {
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

public class Program
  // The UTF-8 bytes of `text`, as an OwningBuffer<byte> (-> ReadOnlySpan<byte>).
  static method Buf(text: string): owned OwningBuffer<byte>
    using var a := Encoding.UTF8.GetBytes(text);
    var b := new OwningBuffer<byte>(a.Count);
    for var i in 0..<a.Count do
      b[i] := a[i];
    end;
    return b;
  end Buf;

  public static method Main()
    var good := "{\"V\": 7, \"Name\": \"box\"}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var bufWs := Buf(ws);
    using var bufBad := Buf(bad);
    using var q := Json.ParseOwned<Box>(bufWs.AsReadOnlySpan());
    Console.WriteLine(q.V);
    try
      using var q := Json.ParseOwned<Box>(bufBad.AsReadOnlySpan());
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.ParseOwned (span, options) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_span_options_form_asserts_document_exhaustion_spec_2_15) {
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

public class Program
  // The UTF-8 bytes of `text`, as an OwningBuffer<byte> (-> ReadOnlySpan<byte>).
  static method Buf(text: string): owned OwningBuffer<byte>
    using var a := Encoding.UTF8.GetBytes(text);
    var b := new OwningBuffer<byte>(a.Count);
    for var i in 0..<a.Count do
      b[i] := a[i];
    end;
    return b;
  end Buf;

  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    var good := "{\"V\": 7, \"Name\": \"box\"}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var bufWs := Buf(ws);
    using var bufBad := Buf(bad);
    using var q := Json.ParseOwned<Box>(bufWs.AsReadOnlySpan(), o);
    Console.WriteLine(q.V);
    try
      using var q := Json.ParseOwned<Box>(bufBad.AsReadOnlySpan(), o);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.ParseOwned (arrayspan) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_arrayspan_form_asserts_document_exhaustion_spec_2_15) {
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

public class Program
  public static method Main()
    var good := "{\"V\": 7, \"Name\": \"box\"}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var arrWs := Encoding.UTF8.GetBytes(ws);
    using var arrBad := Encoding.UTF8.GetBytes(bad);
    using var q := Json.ParseOwned<Box>(arrWs.AsReadOnlySpan());
    Console.WriteLine(q.V);
    try
      using var q := Json.ParseOwned<Box>(arrBad.AsReadOnlySpan());
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// Json.ParseOwned (arrayspan, options) tolerates trailing whitespace and faults on a trailing token.
// Spec: stdlib 2.15 Facade faults ("after the root value completes, remaining non-whitespace input raises SerializationException from the facade read itself"; trailing whitespace tolerated); #2349 oracle update from #2353 ruling, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_arrayspan_options_form_asserts_document_exhaustion_spec_2_15) {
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

public class Program
  public static method Main()
    var o := new JsonOptions(false, 2, false, false, 64);
    var good := "{\"V\": 7, \"Name\": \"box\"}";
    var ws := good + "  \n\t \r\n";
    var bad := good + " 7";
    using var arrWs := Encoding.UTF8.GetBytes(ws);
    using var arrBad := Encoding.UTF8.GetBytes(bad);
    using var q := Json.ParseOwned<Box>(arrWs.AsReadOnlySpan(), o);
    Console.WriteLine(q.V);
    try
      using var q := Json.ParseOwned<Box>(arrBad.AsReadOnlySpan(), o);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\ncaught\n"));
}

// a second document, a stray closer and plain garbage after the root value all fault.
// Spec: stdlib 2.15 Facade faults (any remaining non-whitespace input, whatever its token), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_exhaustion_fault_on_trailing_container_and_garbage_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var good := "{\"X\": 3, \"Y\": 4}";
    try
      var q := Json.Parse<Point>(good + good);
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<Point>(good + "}");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
    try
      var q := Json.Parse<Point>(good + "x");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("caught\ncaught\ncaught\n"));
}

// a quoted enum name followed by a token faults; followed by whitespace it reads.
// Spec: stdlib 2.15 Facade faults (the assertion follows the root value whatever its shape: here an enum's string), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_exhaustion_fault_after_scalar_root_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public enum Color: ISerializable, IDeserializable
  Red, Green, Blue;
end Color;

public class Program
  public static method Main()
    Console.WriteLine(Json.Parse<Color>("\"Green\"  ") = Color.Green);
    try
      var c := Json.Parse<Color>("\"Green\" \"Red\"");
      Console.WriteLine("no fault");
    catch SerializationException => Console.WriteLine("caught");
    end;
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\ncaught\n"));
}

// CONTROL (passes on r30-c1, agent path only): the agent path still reads two documents from one stream and disposes with input remaining.
// Spec: stdlib 2.15 Facade faults / Errors (the agent path deliberately carries no such fault: its cursor may rest mid-stream for a subsequent read - the multi-value idiom; deserializer disposal never raises), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, agent_path_carries_no_exhaustion_fault_multi_value_read_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var d := new JsonDeserializer("{\"X\": 1, \"Y\": 2} {\"X\": 3, \"Y\": 4}");
    var a := Point.Deserialize(d);
    var b := Point.Deserialize(d);
    Console.WriteLine(a.X + b.X);
    using var e := new JsonDeserializer("{\"X\": 1, \"Y\": 2} 99 garbage");
    var c := Point.Deserialize(e);
    Console.WriteLine(c.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\n2\n"));
}

// Binary.Parse (span) faults when a trailing byte follows the root value.
// Spec: stdlib 2.15 Facade faults (the exhaustion assertion applies to every facade read: `Binary.Parse`/`ParseOwned` included); SPEC QUESTION Q1 (what is 'non-whitespace' for a byte stream) - this row uses byte 0xFF, non-whitespace on any reading, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_span_form_asserts_document_exhaustion_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  // `src` followed by one extra byte.
  static method Plus(src: ReadOnlySpan<byte>, extra: byte): owned OwningBuffer<byte>
    var b := new OwningBuffer<byte>(src.Length + 1);
    for var i in 0..<src.Length do
      b[i] := src[i];
    end;
    b[src.Length] := extra;
    return b;
  end Plus;

  public static method Main()
    var v := new Person("Zoe", 30, true);
    using var good := Binary.ToBytes(v);
    using var bad := Plus(good.AsReadOnlySpan(), 255);
    try
      var q := Binary.Parse<Person>(bad.AsReadOnlySpan());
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

// Binary.Parse (arrayspan) faults when a trailing byte follows the root value.
// Spec: stdlib 2.15 Facade faults (the exhaustion assertion applies to every facade read: `Binary.Parse`/`ParseOwned` included); SPEC QUESTION Q1 (what is 'non-whitespace' for a byte stream) - this row uses byte 0xFF, non-whitespace on any reading, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_arrayspan_form_asserts_document_exhaustion_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  // `src` followed by one extra byte.
  static method Plus(src: ReadOnlySpan<byte>, extra: byte): owned OwningBuffer<byte>
    var b := new OwningBuffer<byte>(src.Length + 1);
    for var i in 0..<src.Length do
      b[i] := src[i];
    end;
    b[src.Length] := extra;
    return b;
  end Plus;

  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    var v := new Person("Zoe", 30, true);
    using var good := Binary.ToBytes(v);
    using var bad := Plus(good.AsReadOnlySpan(), 255);
    using var badArr := Arr(bad.AsReadOnlySpan());
    try
      var q := Binary.Parse<Person>(badArr.AsReadOnlySpan());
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

// Binary.ParseOwned (span) faults when a trailing byte follows the root value.
// Spec: stdlib 2.15 Facade faults (the exhaustion assertion applies to every facade read: `Binary.Parse`/`ParseOwned` included); SPEC QUESTION Q1 (what is 'non-whitespace' for a byte stream) - this row uses byte 0xFF, non-whitespace on any reading, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_span_form_asserts_document_exhaustion_spec_2_15) {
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

public class Program
  // `src` followed by one extra byte.
  static method Plus(src: ReadOnlySpan<byte>, extra: byte): owned OwningBuffer<byte>
    var b := new OwningBuffer<byte>(src.Length + 1);
    for var i in 0..<src.Length do
      b[i] := src[i];
    end;
    b[src.Length] := extra;
    return b;
  end Plus;

  public static method Main()
    var v := new Box(7, "box");
    using var good := Binary.ToBytes(v);
    using var bad := Plus(good.AsReadOnlySpan(), 255);
    try
      using var q := Binary.ParseOwned<Box>(bad.AsReadOnlySpan());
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

// Binary.ParseOwned (arrayspan) faults when a trailing byte follows the root value.
// Spec: stdlib 2.15 Facade faults (the exhaustion assertion applies to every facade read: `Binary.Parse`/`ParseOwned` included); SPEC QUESTION Q1 (what is 'non-whitespace' for a byte stream) - this row uses byte 0xFF, non-whitespace on any reading, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_arrayspan_form_asserts_document_exhaustion_spec_2_15) {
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

public class Program
  // `src` followed by one extra byte.
  static method Plus(src: ReadOnlySpan<byte>, extra: byte): owned OwningBuffer<byte>
    var b := new OwningBuffer<byte>(src.Length + 1);
    for var i in 0..<src.Length do
      b[i] := src[i];
    end;
    b[src.Length] := extra;
    return b;
  end Plus;

  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    var v := new Box(7, "box");
    using var good := Binary.ToBytes(v);
    using var bad := Plus(good.AsReadOnlySpan(), 255);
    using var badArr := Arr(bad.AsReadOnlySpan());
    try
      using var q := Binary.ParseOwned<Box>(badArr.AsReadOnlySpan());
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

// ===========================================================================
// Binary ignoreUnknownFields
// ===========================================================================

// Binary.Parse (span): unknown field raises under the default.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
// Also depends on an AGENT-level behaviour: BinaryDeserializer strict mode does not fault on an unknown trailing field in the plain agent case on r30-c1 (Point read over Point3 bytes returns without a fault), and the ArraySpan pair is tracked by #2352/#3847; this row may stay RED after the facade lands until the agent is fixed.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_span_unknown_field_strict_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public record Point3(X: int, Y: int, Z: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var extra := new Point3(1, 2, 3);
    using var blob := Binary.ToBytes(extra);
    try
      var q := Binary.Parse<Point>(blob.AsReadOnlySpan());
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

// Binary.Parse (span): unknown field is skipped with ignoreUnknownFields positional true.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_span_unknown_field_positional_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public record Point3(X: int, Y: int, Z: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var extra := new Point3(1, 2, 3);
    using var blob := Binary.ToBytes(extra);
    var q := Binary.Parse<Point>(blob.AsReadOnlySpan(), true);
    Console.WriteLine(q.X + q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
}

// Binary.Parse (span): unknown field is skipped with ignoreUnknownFields named true.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_span_unknown_field_named_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public record Point3(X: int, Y: int, Z: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var extra := new Point3(1, 2, 3);
    using var blob := Binary.ToBytes(extra);
    var q := Binary.Parse<Point>(blob.AsReadOnlySpan(), ignoreUnknownFields := true);
    Console.WriteLine(q.X + q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
}

// Binary.Parse (arrayspan): unknown field raises under the default.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
// Also depends on an AGENT-level behaviour: BinaryDeserializer strict mode does not fault on an unknown trailing field in the plain agent case on r30-c1 (Point read over Point3 bytes returns without a fault), and the ArraySpan pair is tracked by #2352/#3847; this row may stay RED after the facade lands until the agent is fixed.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_arrayspan_unknown_field_strict_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public record Point3(X: int, Y: int, Z: int): ISerializable, IDeserializable;

public class Program
  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    using var extra := new Point3(1, 2, 3);
    using var blob := Binary.ToBytes(extra);
    using var arr := Arr(blob.AsReadOnlySpan());
    try
      var q := Binary.Parse<Point>(arr.AsReadOnlySpan());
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

// Binary.Parse (arrayspan): unknown field is skipped with ignoreUnknownFields positional true.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_arrayspan_unknown_field_positional_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public record Point3(X: int, Y: int, Z: int): ISerializable, IDeserializable;

public class Program
  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    using var extra := new Point3(1, 2, 3);
    using var blob := Binary.ToBytes(extra);
    using var arr := Arr(blob.AsReadOnlySpan());
    var q := Binary.Parse<Point>(arr.AsReadOnlySpan(), true);
    Console.WriteLine(q.X + q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
}

// Binary.Parse (arrayspan): unknown field is skipped with ignoreUnknownFields named true.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_arrayspan_unknown_field_named_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public record Point3(X: int, Y: int, Z: int): ISerializable, IDeserializable;

public class Program
  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    using var extra := new Point3(1, 2, 3);
    using var blob := Binary.ToBytes(extra);
    using var arr := Arr(blob.AsReadOnlySpan());
    var q := Binary.Parse<Point>(arr.AsReadOnlySpan(), ignoreUnknownFields := true);
    Console.WriteLine(q.X + q.Y);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3\n"));
}

// Binary.ParseOwned (span): unknown field raises under the default.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
// Also depends on an AGENT-level behaviour: BinaryDeserializer strict mode does not fault on an unknown trailing field in the plain agent case on r30-c1 (Point read over Point3 bytes returns without a fault), and the ArraySpan pair is tracked by #2352/#3847; this row may stay RED after the facade lands until the agent is fixed.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_span_unknown_field_strict_spec_2_15) {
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
    using var extra := new BoxPlus(7, "box", 99);
    using var blob := Binary.ToBytes(extra);
    try
      using var q := Binary.ParseOwned<Box>(blob.AsReadOnlySpan());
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

// Binary.ParseOwned (span): unknown field is skipped with ignoreUnknownFields positional true.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_span_unknown_field_positional_spec_2_15) {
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
    using var extra := new BoxPlus(7, "box", 99);
    using var blob := Binary.ToBytes(extra);
    using var q := Binary.ParseOwned<Box>(blob.AsReadOnlySpan(), true);
    Console.WriteLine(q.V);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

// Binary.ParseOwned (span): unknown field is skipped with ignoreUnknownFields named true.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_span_unknown_field_named_spec_2_15) {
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
    using var extra := new BoxPlus(7, "box", 99);
    using var blob := Binary.ToBytes(extra);
    using var q := Binary.ParseOwned<Box>(blob.AsReadOnlySpan(), ignoreUnknownFields := true);
    Console.WriteLine(q.V);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

// Binary.ParseOwned (arrayspan): unknown field raises under the default.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
// Also depends on an AGENT-level behaviour: BinaryDeserializer strict mode does not fault on an unknown trailing field in the plain agent case on r30-c1 (Point read over Point3 bytes returns without a fault), and the ArraySpan pair is tracked by #2352/#3847; this row may stay RED after the facade lands until the agent is fixed.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_arrayspan_unknown_field_strict_spec_2_15) {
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
  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    using var extra := new BoxPlus(7, "box", 99);
    using var blob := Binary.ToBytes(extra);
    using var arr := Arr(blob.AsReadOnlySpan());
    try
      using var q := Binary.ParseOwned<Box>(arr.AsReadOnlySpan());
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

// Binary.ParseOwned (arrayspan): unknown field is skipped with ignoreUnknownFields positional true.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_arrayspan_unknown_field_positional_spec_2_15) {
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
  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    using var extra := new BoxPlus(7, "box", 99);
    using var blob := Binary.ToBytes(extra);
    using var arr := Arr(blob.AsReadOnlySpan());
    using var q := Binary.ParseOwned<Box>(arr.AsReadOnlySpan(), true);
    Console.WriteLine(q.V);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

// Binary.ParseOwned (arrayspan): unknown field is skipped with ignoreUnknownFields named true.
// Spec: stdlib 2.15 Unknown-field policy (the `ignoreUnknownFields` parameter, default false, of the `Binary.Parse<T>`/`ParseOwned<T>` facade; strict raises, true skips via SkipValue) and Optional trailing argument (stdlib 1; parameter name is API surface), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_arrayspan_unknown_field_named_spec_2_15) {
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
  // The bytes of `src`, as an Array<byte> (-> ReadOnlyArraySpan<byte>).
  static method Arr(src: ReadOnlySpan<byte>): owned Array<byte>
    var a := new Array<byte>();
    for var i in 0..<src.Length do
      a.Add(src[i]);
    end;
    return a;
  end Arr;

  public static method Main()
    using var extra := new BoxPlus(7, "box", 99);
    using var blob := Binary.ToBytes(extra);
    using var arr := Arr(blob.AsReadOnlySpan());
    using var q := Binary.ParseOwned<Box>(arr.AsReadOnlySpan(), ignoreUnknownFields := true);
    Console.WriteLine(q.V);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7\n"));
}

// a truncated binary document raises SerializationException through the facade.
// Spec: stdlib 2.15 Errors (malformed input raises SerializationException; binary: Offset), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_truncated_input_raises_serialization_exception_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var blob := Binary.ToBytes(new Person("Zoe", 30, true));
    using var cut := new OwningBuffer<byte>(blob.Length - 2);
    for var i in 0..<cut.Length do
      cut[i] := blob[i];
    end;
    try
      var q := Binary.Parse<Person>(cut.AsReadOnlySpan());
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

// ===========================================================================
// ownership and lifetime (leak oracle)
// ===========================================================================

// 100 Json.ToText calls over a class leave it usable and leak nothing.
// Spec: stdlib 2.15 Ownership at the facade (`value` is a borrow at class substitutions; the caller keeps ownership and the disposal obligation; ToText returns a runtime-managed string), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_borrow_caller_keeps_ownership_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public class Box: ISerializable, IDeserializable
  public property V: int;
  public property Name: string;

  public constructor(v: int, name: string)
    V := v;
    Name := name;
  end constructor;
end Box;

public class Program
  public static method Main()
    using var b := new Box(7, "box");
    var n := 0;
    for var i in 0..<100 do
      var t := Json.ToText(b);
      if t.Length = 0 then
        Console.WriteLine("empty");
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
    Console.WriteLine(b.V);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n7\n"));
}

// 100 Json.ToBytes buffers disposed by `using var` leak nothing.
// Spec: stdlib 2.15 Ownership at the facade (`ToBytes` returns `owned OwningBuffer<byte>`, discharged by `using var`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_tobytes_owned_buffer_discharged_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Person("Zoe", 30, true);
    var n := 0;
    for var i in 0..<100 do
      using var blob := Json.ToBytes(p);
      if blob.Length = 0 then
        Console.WriteLine("empty");
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n"));
}

// 100 Json.ParseOwned results disposed by `using var` leak nothing.
// Spec: stdlib 2.15 Ownership at the facade (`ParseOwned<T>` returns `owned T`, discharged by `using var`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_class_discharged_by_using_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  public static method Main()
    var text := "{\"Id\": 4, \"Child\": {\"Label\": \"leaf\"}}";
    var n := 0;
    for var i in 0..<100 do
      using var u := Json.ParseOwned<Trunk>(text);
      if u.Id <> 4 then
        Console.WriteLine("wrong");
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n"));
}

// 100 Json.Parse results holding a string component leak nothing.
// Spec: stdlib 2.15 Ownership at the facade (results are fresh productions; a record's string component is runtime-managed), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_record_with_string_component_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var text := "{\"Name\": \"Zoe\", \"Age\": 30, \"Active\": true}";
    var n := 0;
    for var i in 0..<100 do
      var q := Json.Parse<Person>(text);
      if q.Name <> "Zoe" then
        Console.WriteLine("wrong");
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n"));
}

// 100 faulting Json.ParseOwned calls over a nested class leak nothing.
// Spec: stdlib 2.15 Facade faults (same code raising it) + Ownership (a faulting read discharges the partly built owned value and the deserializer), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_malformed_input_fault_leaks_nothing_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  public static method Main()
    var text := "{\"Id\": 4, \"Child\": {\"Label\": 5}}";
    var hit := 0;
    var n := 0;
    for var i in 0..<100 do
      try
        using var u := Json.ParseOwned<Trunk>(text);
        Console.WriteLine("no fault");
      catch SerializationException => hit := hit + 1;
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
    Console.WriteLine(hit);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n100\n"));
}

// 100 ParseOwned calls that fault on trailing input leak nothing.
// Spec: stdlib 2.15 Facade faults + Ownership (the exhaustion assertion fires AFTER the owned T was produced: the facade must dispose it, not leak it), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_exhaustion_fault_disposes_the_produced_value_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  public static method Main()
    var text := "{\"Id\": 4, \"Child\": {\"Label\": \"leaf\"}} 7";
    var hit := 0;
    var n := 0;
    for var i in 0..<100 do
      try
        using var u := Json.ParseOwned<Trunk>(text);
        Console.WriteLine("no fault");
      catch SerializationException => hit := hit + 1;
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
    Console.WriteLine(hit);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n100\n"));
}

// 100 Parse calls over a string-bearing record that fault on trailing input leak nothing.
// Spec: stdlib 2.15 Facade faults + Ownership (a record read that faults at the exhaustion check releases its string component), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_exhaustion_fault_record_with_string_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var text := "{\"Name\": \"Zoe\", \"Age\": 30, \"Active\": true} 7";
    var hit := 0;
    var n := 0;
    for var i in 0..<100 do
      try
        var q := Json.Parse<Person>(text);
        Console.WriteLine("no fault");
      catch SerializationException => hit := hit + 1;
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
    Console.WriteLine(hit);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n100\n"));
}

// 100 faulting Json.ToText / Json.ToBytes calls leak nothing.
// Spec: stdlib 2.15 Facade faults (the JSON write path's non-finite float raises; the facade-owned serializer is disposed on the fault path), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_non_finite_write_fault_leaks_nothing_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public record Reading(F: double): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var r := new Reading(Double.NaN);
    var hit := 0;
    var n := 0;
    for var i in 0..<100 do
      try
        var t := Json.ToText(r);
        Console.WriteLine("no fault");
      catch SerializationException => hit := hit + 1;
      end;
      try
        using var b := Json.ToBytes(r);
        Console.WriteLine("no fault");
      catch SerializationException => hit := hit + 1;
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
    Console.WriteLine(hit);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n200\n"));
}

// 100 Binary round trips (record with string, class tree) leak nothing.
// Spec: stdlib 2.15 Ownership at the facade (`Binary.ToBytes` owned buffer, `Binary.ParseOwned` owned T, `Binary.Parse` string component), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_and_parse_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  public static method Main()
    var p := new Person("Zoe", 30, true);
    using var t := new Trunk(4, new Leaf("leaf"));
    var n := 0;
    for var i in 0..<100 do
      using var b1 := Binary.ToBytes(p);
      var q := Binary.Parse<Person>(b1.AsReadOnlySpan());
      using var b2 := Binary.ToBytes(t);
      using var u := Binary.ParseOwned<Trunk>(b2.AsReadOnlySpan());
      if q.Name <> "Zoe" or u.Child.Label <> "leaf" then
        Console.WriteLine("wrong");
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n"));
}

// 100 faulting Binary.ParseOwned calls over a truncated class document leak nothing.
// Spec: stdlib 2.15 Facade faults (binary malformed input) + Ownership, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_truncated_fault_leaks_nothing_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  public static method Main()
    using var t := new Trunk(4, new Leaf("leaf"));
    using var blob := Binary.ToBytes(t);
    using var cut := new OwningBuffer<byte>(blob.Length - 3);
    for var j in 0..<cut.Length do
      cut[j] := blob[j];
    end;
    var hit := 0;
    var n := 0;
    for var i in 0..<100 do
      try
        using var u := Binary.ParseOwned<Trunk>(cut.AsReadOnlySpan());
        Console.WriteLine("no fault");
      catch SerializationException => hit := hit + 1;
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
    Console.WriteLine(hit);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n100\n"));
}

// 100 Binary.ParseOwned calls that fault on a trailing byte leak nothing.
// Spec: stdlib 2.15 Facade faults + Ownership (exhaustion fault after the owned T was produced), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_exhaustion_fault_disposes_the_produced_value_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  // `src` followed by one extra byte.
  static method Plus(src: ReadOnlySpan<byte>, extra: byte): owned OwningBuffer<byte>
    var b := new OwningBuffer<byte>(src.Length + 1);
    for var i in 0..<src.Length do
      b[i] := src[i];
    end;
    b[src.Length] := extra;
    return b;
  end Plus;

  public static method Main()
    using var t := new Trunk(4, new Leaf("leaf"));
    using var good := Binary.ToBytes(t);
    using var bad := Plus(good.AsReadOnlySpan(), 255);
    var hit := 0;
    var n := 0;
    for var i in 0..<100 do
      try
        using var u := Binary.ParseOwned<Trunk>(bad.AsReadOnlySpan());
        Console.WriteLine("no fault");
      catch SerializationException => hit := hit + 1;
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
    Console.WriteLine(hit);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n100\n"));
}

// 100 Json.ParseOwned calls over an aliasing class graph leak nothing.
// Spec: stdlib 2.15 JSON mapping (identity tokens) + Ownership (ParseOwned over an aliasing graph), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_hub_graph_parseowned_100x_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public class Slot: ISerializable, IDeserializable
  public property Name: string;

  public constructor(name: string)
    Name := name;
  end constructor;
end Slot;

public class Hub: ISerializable, IDeserializable
  public owned Target: Slot;
  public Alias: Slot?;

  public constructor(owned target: Slot, alias: Slot?)
    Target := target;
    Alias := alias;
  end constructor;

  public constructor(owned target: Slot)
    Target := target;
    Alias := Target;
  end constructor;
end Hub;

public class Program
  public static method Main()
    using var hub := new Hub(new Slot("alpha"));
    var text := Json.ToText(hub);
    var n := 0;
    for var i in 0..<100 do
      using var back := Json.ParseOwned<Hub>(text);
      if back.Alias?.Name <> "alpha" then
        Console.WriteLine("wrong");
      end;
      n := n + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("100\n"));
}

// a Json.Parse result stays valid after the buffer it was read from is disposed.
// Spec: stdlib 2.15 Ownership at the facade ("the deserializer's input-span borrow is bounded by the call itself, so the caller's obligation to keep the backing bytes alive ends when the call returns"), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, facade_read_span_borrow_ends_with_the_call_json_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public record Person(Name: string, Age: int, Active: bool): ISerializable, IDeserializable;

public class Program
  // The spec's own LoadPoint shape: the buffer dies inside the call, the result outlives it.
  static method LoadPerson(): Person
    using var blob := Json.ToBytes(new Person("Zoe", 30, true));
    return Json.Parse<Person>(blob.AsReadOnlySpan());
  end LoadPerson;

  static method LoadPersonBinary(): Person
    using var blob := Binary.ToBytes(new Person("Zoe", 30, true));
    return Binary.Parse<Person>(blob.AsReadOnlySpan());
  end LoadPersonBinary;

  public static method Main()
    var q := LoadPerson();
    var r := LoadPersonBinary();
    Console.WriteLine(q.Name);
    Console.WriteLine(q.Age);
    Console.WriteLine(r.Name);
    Console.WriteLine(r = q);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("Zoe\n30\nZoe\nTrue\n"));
}

// a ParseOwned class is passed as a borrow to Binary.ToBytes and read back.
// Spec: stdlib 2.15 `Reencode` example (`using var order := Json.ParseOwned<Order>(text); using var blob := Binary.ToBytes(order);`; the final `File.WriteAllBytes` is omitted - no path outside the sandbox), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, facade_reencode_example_class_parseowned_then_binary_tobytes_spec_2_15) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public class Leaf: ISerializable, IDeserializable
  public property Label: string;

  public constructor(label: string)
    Label := label;
  end constructor;
end Leaf;

public class Trunk: ISerializable, IDeserializable
  public property Id: int;
  public owned Child: Leaf;

  public constructor(id: int, owned child: Leaf)
    Id := id;
    Child := child;
  end constructor;
end Trunk;

public class Program
  public static method Main()
    using var trunk := Json.ParseOwned<Trunk>("{\"Id\": 4, \"Child\": {\"Label\": \"leaf\"}}");
    using var blob := Binary.ToBytes(trunk);
    using var back := Binary.ParseOwned<Trunk>(blob.AsReadOnlySpan());
    Console.WriteLine(back.Id);
    Console.WriteLine(back.Child.Label);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\nleaf\n"));
}

// a user generic method over `T: ISerializable` can call Json.ToText and Binary.ToBytes.
// Spec: stdlib 2.15 ("The write family is ordinary generic code": `ToText`/`ToBytes` reach `value.Serialize(s)` through their constraint and are user-writable Bezel), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_generic_wrapper_is_ordinary_user_code_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Box: ISerializable, IDeserializable
  public property V: int;
  public property Name: string;

  public constructor(v: int, name: string)
    V := v;
    Name := name;
  end constructor;
end Box;

public class Program
  static method Wrap<T>(value: T): string where T: ISerializable
    return Json.ToText(value);
  end Wrap;

  public static method Main()
    Console.WriteLine(Wrap(new Point(3, 4)) = Json.ToText(new Point(3, 4)));
    using var b := new Box(7, "box");
    Console.WriteLine(Wrap(b) = Json.ToText(b));
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\n"));
}

// ===========================================================================
// compile-time rejections
// ===========================================================================

// Json.Parse<Box> over a class T is a compile error naming ParseOwned.
// Spec: stdlib 2.15 ("`Parse<T>` ... rejects a class-typed `T` at compile time with a diagnostic directing to `ParseOwned<T>`"); corpus l2_15_0002, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_over_class_target_rejected_pointing_at_parseowned_spec_2_15) {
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

public class Program
  public static method Main()
    var b := Json.Parse<Box>("{}");  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":17:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "ParseOwned"));
}

// Binary.Parse<Box> over a class T is a compile error naming ParseOwned.
// Spec: stdlib 2.15 (`Binary.Parse<T>` is the value-target form; a class-typed T is rejected directing to `ParseOwned<T>`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_over_class_target_rejected_pointing_at_parseowned_spec_2_15) {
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

public class Program
  public static method Main()
    using var blob := Binary.ToBytes(new Box(1, "x"));
    var b := Binary.Parse<Box>(blob.AsReadOnlySpan());  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":18:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "ParseOwned"));
}

// Json.ParseOwned<Point> over a record T violates the class constraint.
// Spec: stdlib 2.15 (`ParseOwned<T>(...) where T: class, IDeserializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_over_record_target_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var p := Json.ParseOwned<Point>("{}");  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Point"));
}

// Binary.ParseOwned<Point> over a record T violates the class constraint.
// Spec: stdlib 2.15 (`Binary.ParseOwned<T>(...) where T: class, IDeserializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_over_record_target_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var blob := Binary.ToBytes(new Point(1, 2));
    using var p := Binary.ParseOwned<Point>(blob.AsReadOnlySpan());  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":10:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Point"));
}

// Json.ParseOwned<Link> over a shared-node class is a compile error.
// Spec: stdlib 2.15 ("A class whose factory has the third 2.14 shape - `Deserialize(d): owned Shared<C>` - has no facade form ...; `ParseOwned<C>` over such a class is a compile-time error"), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parseowned_over_shared_node_class_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Link: ISerializable, IDeserializable
  public property N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Serialize(s: ISerializer)
    s.BeginObject(1);
    s.WriteFieldName("N");
    s.WriteInt(N);
    s.EndObject();
  end Serialize;

  public static method Deserialize(d: IDeserializer): owned Shared<Link>
    _ := d.BeginObject();
    _ := d.ReadFieldName();
    var n := d.ReadInt();
    d.EndObject();
    return new Shared<Link>(new Link(int(n)));
  end Deserialize;
end Link;

public class Program
  public static method Main()
    using var l := Json.ParseOwned<Link>("{\"N\": 1}");  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":30:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Link"));
}

// Binary.ParseOwned<Link> over a shared-node class is a compile error.
// Spec: stdlib 2.15 (the shared-node entry has no facade form; Binary included), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parseowned_over_shared_node_class_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Link: ISerializable, IDeserializable
  public property N: int;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Serialize(s: ISerializer)
    s.BeginObject(1);
    s.WriteFieldName("N");
    s.WriteInt(N);
    s.EndObject();
  end Serialize;

  public static method Deserialize(d: IDeserializer): owned Shared<Link>
    _ := d.BeginObject();
    _ := d.ReadFieldName();
    var n := d.ReadInt();
    d.EndObject();
    return new Shared<Link>(new Link(int(n)));
  end Deserialize;
end Link;

public class Program
  public static method Main()
    using var blob := Binary.ToBytes(new Link(1));
    using var l := Binary.ParseOwned<Link>(blob.AsReadOnlySpan());  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":31:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Link"));
}

// Json.ToText over a type that does not declare ISerializable violates the constraint.
// Spec: stdlib 2.15 (`ToText<T>(value: T): string where T: ISerializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_totext_over_non_serializable_type_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record NotSer(A: int);

public class Program
  public static method Main()
    var t := Json.ToText(new NotSer(1));  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "ISerializable"));
}

// Binary.ToBytes over a type that does not declare ISerializable violates the constraint.
// Spec: stdlib 2.15 (`Binary.ToBytes<T>(value: T) where T: ISerializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_tobytes_over_non_serializable_type_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record NotSer(A: int);

public class Program
  public static method Main()
    using var b := Binary.ToBytes(new NotSer(1));  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "ISerializable"));
}

// Json.Parse over a type that does not declare IDeserializable violates the constraint.
// Spec: stdlib 2.15 (`Parse<T>(...) where T: IDeserializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_over_non_deserializable_type_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record NotSer(A: int);

public class Program
  public static method Main()
    var q := Json.Parse<NotSer>("{}");  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "IDeserializable"));
}

// Binary.Parse over a type that does not declare IDeserializable violates the constraint.
// Spec: stdlib 2.15 (`Binary.Parse<T>(...) where T: IDeserializable`), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_over_non_deserializable_type_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record NotSer(A: int);

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var blob := Binary.ToBytes(new Point(1, 2));
    var q := Binary.Parse<NotSer>(blob.AsReadOnlySpan());  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":12:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "IDeserializable"));
}

// Json is unresolved without `import System.Serialization`.
// Spec: stdlib 2.15 ("the one-shot facades `Json` and `Binary` are declared beside them under the same import"; `System.Serialization` is not auto-imported), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_facade_requires_import_system_serialization_spec_2_15) {
    // Leg 1: the facade exists and works under the import (so this row is RED on a base without it).
    JitResult ok = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    Console.WriteLine(Json.ToText(new Point(1, 2)).Length > 0);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(ok.ran);
    BEZEL_EXPECT_EQ(ok.stdoutText, std::string("True\n"));
    // Leg 2: the rejection.
    JitResult r = runAot(R"BZ(module M;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var t := Json.ToText(new Point(1, 2));  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":7:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Json"));
}

// Binary is unresolved without `import System.Serialization`.
// Spec: stdlib 2.15 (the facades require the `System.Serialization` import), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_facade_requires_import_system_serialization_spec_2_15) {
    // Leg 1: the facade exists and works under the import (so this row is RED on a base without it).
    JitResult ok = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var b := Binary.ToBytes(new Point(1, 2));
    Console.WriteLine(b.Length > 0);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(ok.ran);
    BEZEL_EXPECT_EQ(ok.stdoutText, std::string("True\n"));
    // Leg 2: the rejection.
    JitResult r = runAot(R"BZ(module M;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var b := Binary.ToBytes(new Point(1, 2));  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":7:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Binary"));
}

// Binary.ToText does not exist.
// Spec: stdlib 2.15 ("The binary format is bytes-only: no text form"), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_has_no_text_form_totext_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var t := Binary.ToText(new Point(1, 2));  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "ToText"));
}

// Binary.Parse<Point>(string) does not exist.
// Spec: stdlib 2.15 (`Binary.Parse<T>` declares only the two byte-span input forms; no `string` form), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_parse_string_form_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var q := Binary.Parse<Point>("{}");  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Parse"));
}

// Binary.ToBytes(value, JsonOptions) does not exist.
// Spec: stdlib 2.15 ("[Binary] has no options record"; `Binary.ToBytes<T>(value: T)` is the one write member), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, binary_tobytes_takes_no_options_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var b := Binary.ToBytes(new Point(1, 2), new JsonOptions(false, 2, false, false, 64));  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "ToBytes"));
}

// Json.Parse<Point>(text, true) does not exist.
// Spec: stdlib 2.15 (`Json.Parse<T>` declares `options: JsonOptions`, not the binary format's `ignoreUnknownFields` bool; the options record names no default constant), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_takes_no_ignore_unknown_bool_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var q := Json.Parse<Point>("{}", true);  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Parse"));
}

// Json.Parse<Point>(42) is not one of the declared input forms.
// Spec: stdlib 2.15 (the input forms mirror the JsonDeserializer constructor set: string, ReadOnlySpan<byte>, ReadOnlyArraySpan<byte>), v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_parse_int_input_form_rejected_spec_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var q := Json.Parse<Point>(42);  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Parse"));
}

// new Json() is rejected: Json is a static class.
// Spec: stdlib 2.15 ("Two static classes, declared in System.Serialization": `public static class Json`); spec §11.7 static classes, v0.360.
BEZEL_TEST(codegen_json_binary_facade_spec_2_15, json_is_a_static_class_not_constructible_spec_2_15) {
    // Leg 1: the facade exists and works under the import (so this row is RED on a base without it).
    JitResult ok = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    Console.WriteLine(Json.ToText(new Point(1, 2)).Length > 0);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(ok.ran);
    BEZEL_EXPECT_EQ(ok.stdoutText, std::string("True\n"));
    // Leg 2: the rejection.
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var j := new Json();  // BAD
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":9:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, "Json"));
}
