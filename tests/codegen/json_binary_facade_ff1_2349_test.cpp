// Regression rows for the F6 fix-forward (#2349, the `Json` / `Binary` one-shot
// facades): one row group per defect the non-author review of the F6
// implementation found (review r43-rev-c107-f6-impl, probes p1c/p1d, o5,
// c4a/c4c, k). Each row is RED on the F6 implementation tip a1444e43b and
// GREEN with its fix. The frozen milestone rows stay in
// json_binary_facade_spec_2_15_test.cpp.
//
// Normative sources: stdlib v0.360 section 2.14 (the recognized `Deserialize`
// factory shapes) and section 2.15 (the facades, "Ownership at the facade":
// "The results are fresh productions"); language spec v0.360 section 2.2
// (a local declaration shadows an imported name), section 12.1 (virtual
// dispatch) and section 28.3 (borrows), section 28.9 (runtime-managed types).

#include <string>

#include "support/aot_result_asserts.hpp"   // diagnosticMessageContains / failedAtCompileTimeWithRealLocation
#include "support/aot_support.hpp"   // runAot / runAotChecked
#include "test_harness.hpp"

using bezel::test::JitResult;
using bezel::test::runAot;
using bezel::test::runAotChecked;

// ===========================================================================
// Defect 1: the freshness predicate's FORWARDING arm read one body for a
// dynamically dispatched method. A record returned through a virtual
// forwarder, or a static forwarder to a virtual method, was judged a fresh
// production, so the caller released a string an override only BORROWED from
// its own field (heap-use-after-free). Spec §12.1 (an `override` replaces the
// body that runs), §28.3 (a borrowed field is not the caller's to release),
// §28.9, v0.360.
// ===========================================================================

// A virtual forwarder `Make(n) => Base.Mk(n)` (Mk mints) whose override
// borrows `_name`: the caller must not release the override's payload.
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, virtual_forwarder_override_borrowing_field_no_uaf_spec_12_1_28_3) {
    JitResult r = runAotChecked(R"BZ(module M;

public record P(Name: string, Age: int);

public class Base
  public static method Mk(n: int): P => new P("base" + n.ToString(), n);
  public virtual method Make(n: int): P => Base.Mk(n);
end Base;

public class Derived: Base
  private _name: string;
  public constructor(n: int)
    _name := "stored" + n.ToString();
  end constructor;
  public override method Make(n: int): P => new P(_name, n);
end Derived;

public class Program
  public static method Use(b: Base, i: int): int
    var p := b.Make(i);
    return p.Name.Length;
  end Use;
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var d := new Derived(i);
      total := total + Program.Use(d, i);
      total := total + Program.Use(d, i);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3380\n"));
}

// A STATIC forwarder `Fwd(b, n) => b.Make(n)` to a virtual method whose base
// body mints but whose override borrows `_name`.
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, static_forwarder_to_virtual_override_no_uaf_spec_12_1_28_3) {
    JitResult r = runAotChecked(R"BZ(module M;

public record P(Name: string, Age: int);

public class Base
  public virtual method Make(n: int): P => new P("base" + n.ToString(), n);
end Base;

public class Derived: Base
  private _name: string;
  public constructor(n: int)
    _name := "stored" + n.ToString();
  end constructor;
  public override method Make(n: int): P => new P(_name, n);
end Derived;

public class F
  public static method Fwd(b: Base, n: int): P => b.Make(n);
end F;

public class Program
  public static method Use(b: Base, i: int): int
    var p := F.Fwd(b, i);
    return p.Name.Length;
  end Use;
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      using var d := new Derived(i);
      total := total + Program.Use(d, i);
      total := total + Program.Use(d, i);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("3380\n"));
}

// ===========================================================================
// Defect 2: the facade's `T.Deserialize(d)` binder took the FIRST
// one-parameter static `Deserialize`. Stdlib §2.14 recognizes the factory by
// its shape, `public static method Deserialize(d: IDeserializer): T`; another
// overload (`Deserialize(s: string)`) is an ordinary method. Binding it passed
// the deserializer as a string (type confusion). Stdlib §2.14, §2.15, v0.360.
// ===========================================================================

// The string overload is declared FIRST; `Json.Parse<P>` must still read
// through the recognized `Deserialize(d: IDeserializer)` factory.
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, json_parse_selects_recognized_factory_over_earlier_string_overload_spec_2_14_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class Holder
  public static readonly S: string := "c" + 7.ToString();
end Holder;

public record P(Name: string, Age: int): ISerializable, IDeserializable
  public static method Deserialize(s: string): P => new P(s + "!", 1);
  public static method Deserialize(d: IDeserializer): P
    d.BeginObject();
    _ := d.ReadFieldName();
    var n := d.ReadString();
    _ := d.ReadFieldName();
    var a := d.ReadInt();
    d.EndObject();
    return new P(Holder.S, n.Length + int(a));
  end Deserialize;
end P;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var p := Json.Parse<P>("{\"Name\": \"Zoe\", \"Age\": 30}");
      total := total + p.Name.Length + p.Age;
    end;
    Console.WriteLine(total);
    Console.WriteLine(Holder.S);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("7000\nc7\n"));
}

// INTERIM PIN of an implementation limit, NOT a spec rule: it flips with
// #9604. Spec §9.8 *Suppression and interaction* suppresses synthesis only
// for a RECOGNIZED static `Deserialize`, so this program is valid and should
// print `Zoe` through the synthesized factory. This implementation suppresses
// synthesis for ANY member named `Deserialize`, so the type has no factory for
// the facade to call; the facade call is declined at compile time with an
// implementation-limit diagnostic citing #9604, instead of miscompiling
// (review o5). When #9604 lands, this row becomes a `run` row printing `Zoe`.
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, json_parse_without_recognized_factory_interim_limit_until_9604) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record P(Name: string, Age: int): ISerializable, IDeserializable
  public static method Deserialize(s: string): P => new P(s + "!", 1);
end P;

public class Program
  public static method Main()
    var p := Json.Parse<P>("{\"Name\": \"Zoe\", \"Age\": 30}");  // BAD
    Console.WriteLine(p.Name);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(!r.ran);
    BEZEL_EXPECT_TRUE(bezel::test::failedAtCompileTimeWithRealLocation(r));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(r, ":11:"));
    BEZEL_EXPECT_TRUE(bezel::test::diagnosticMessageContains(
        r, "implementation limit, #9604"));
}

// ===========================================================================
// Defect 3: the facade prelude is prepended into the user's unit, so its
// bodies resolved `JsonOptions`, `JsonDeserializer`, ... in the USER's module
// scope, where a user declaration of that name wins (spec §2.2: "imports make
// names visible, locals win"). A program that declares such a type and never
// names the facade stopped compiling, with errors citing prelude lines. The
// facade must bind the standard library's types whatever the user declares.
// Spec §2.2, stdlib §2.15, v0.360.
// ===========================================================================

// A user `record JsonOptions` beside `import System.Serialization;`, no facade
// use (review c4a): compiles and runs exactly as it does without the facade.
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, user_jsonoptions_record_does_not_capture_facade_prelude_spec_2_2_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record JsonOptions(Depth: int);

public record P(Name: string, Age: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var o := new JsonOptions(3);
    using var s := new JsonSerializer();
    var p := new P("a", 1);
    p.Serialize(s);
    Console.WriteLine(s.ToString());
    Console.WriteLine(o.Depth);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText,
                    std::string("{\"Name\":\"a\",\"Age\":1}\n3\n"));
}

// A user `class JsonDeserializer` beside the import (review c4c).
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, user_jsondeserializer_class_does_not_capture_facade_prelude_spec_2_2_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public class JsonDeserializer
  public property N: int;
  public constructor(n: int)
    N := n;
  end constructor;
end JsonDeserializer;

public class Program
  public static method Main()
    var d := new JsonDeserializer(4);
    Console.WriteLine(d.N);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("4\n"));
}

// The facade itself still works beside user types named like every agent and
// option type its bodies spell: `Json.ToText` / `Json.Parse` and
// `Binary.ToBytes` / `Binary.Parse` bind the standard library's types.
BEZEL_TEST(codegen_json_binary_facade_ff1_2349, facade_round_trips_beside_user_types_named_like_its_agents_spec_2_2_2_15) {
    JitResult r = runAot(R"BZ(module M;

import System.Serialization;

public record JsonOptions(Depth: int);
public class JsonSerializer
  public property N: int;
end JsonSerializer;
public class JsonDeserializer
  public property N: int;
end JsonDeserializer;
public class BinarySerializer
  public property N: int;
end BinarySerializer;
public class BinaryDeserializer
  public property N: int;
end BinaryDeserializer;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var p := new Point(3, 4);
    var text := Json.ToText(p);
    var q := Json.Parse<Point>(text);
    Console.WriteLine(q = p);
    using var bytes := Binary.ToBytes(p);
    var b := Binary.Parse<Point>(bytes.AsReadOnlySpan());
    Console.WriteLine(b = p);
    Console.WriteLine(new JsonOptions(5).Depth);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("True\nTrue\n5\n"));
}

// ===========================================================================
// Defect 4: `var m := Json.Parse<Msg>(...)` on a value-like CHOICE leaked its
// string payload, while the agent spelling it is defined as
// (`var m := Msg.Deserialize(d);`, the stdlib §2.14 factory) releases it.
// Stdlib §2.15 *Ownership at the facade*: "The results are fresh
// productions"; `Parse<T>` reads "a record, enum, or value-like choice".
// Spec §9.8, §28.9, v0.360.
// ===========================================================================

BEZEL_TEST(codegen_json_binary_facade_ff1_2349, json_parse_value_like_choice_bound_local_no_leak_spec_2_15_28_9) {
    JitResult r = runAotChecked(R"BZ(module M;

import System.Serialization;

public choice Msg: ISerializable, IDeserializable
  Text(s: string),
  Empty;
end Msg;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var m := Json.Parse<Msg>("{\"$case\": \"Text\", \"s\": \"hello\"}");
      total := total + (case m of Text(var s) => s.Length, Empty => 0);
    end;
    Console.WriteLine(total);
  end Main;
end Program;
)BZ");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.exitCode, 0);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("1000\n"));
}
