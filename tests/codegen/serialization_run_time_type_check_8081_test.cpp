// fix #8081 — §9.8's run-time type check: the synthesized `Serialize` of a
// class `C` with no `polymorphic` registry of its own raises
// `SerializationException` when the receiver's run-time type is a class
// derived from `C` (§9.8, v0.376).
//
// THE RULE. §9.8 (v0.376) *Synthesized `Serialize`* clause 3:
//
//   "The run-time type check. The synthesized `Serialize` of a class `C` with
//   no `polymorphic` registry of its own writes `C`'s form, and raises
//   `SerializationException` when the receiver's run-time type is a class
//   derived from `C`, because that form omits the derived class's own
//   components and reads back as a `C`. This is the registry's closed-set
//   rule with `C` as the set's one member. It holds however the member is
//   reached: as a component's `Serialize`, through a `C`-typed receiver, or
//   as the member a derived class inherits."
//
// and §9.8 *Inherited components* clause 4, from the other side: "A class
// that conforms to `ISerializable` only through a base whose `Serialize` is
// synthesized inherits that member, which raises `SerializationException` for
// an instance of the class".
//
// WITHOUT THE CHECK, the base's form is written for the derived instance and
// reads back as a `C` — the derived class's own components are silently
// dropped, which is the defect this issue reports.
//
// The receiver's run-time type is the class instance's vtable slot 0 — its own
// type descriptor — so the check is one pointer comparison against the
// synthesizing class's descriptor (`Emitter::emitClassSerialize`).
//
// VERIFY-FIRST (scripts/agent_check.sh --probe --asan, pre-fix `bezelc`): the
// program below compiled, ran, and printed "ok" twice — the derived instance
// was written in the base's form instead of raising.
//
// All types/methods verified against Bezel_Language_Spec.md. No invented
// APIs.

#include <string>

#include "support/aot_support.hpp"   // runAot — AOT test harness
#include "test_harness.hpp"

using bezel::test::runAot;

namespace {

// The corpus repro (s9_8_0047), verbatim: a `Base` instance serializes, and
// a `Derived` instance reached through a `Base`-typed receiver raises.
BEZEL_TEST(codegen_serialization_run_time_type_check_8081,
           derived_instance_through_base_receiver_raises_spec_9_8) {
    auto r = runAot(
        "module Conf; "
        "import System.Serialization; "
        "public class Base: ISerializable "
        "  public V: int := 1; "
        "  public constructor() end constructor; "
        "end Base; "
        "public class Derived: Base "
        "  public constructor() end constructor; "
        "end Derived; "
        "public class Program "
        "  public static method Main() "
        "    using var b := new Base(); "
        "    using var d := new Derived(); "
        "    Write(b); "
        "    Write(d); "
        "  end Main; "
        "  private static method Write(x: Base) "
        "    try "
        "      using var s := new JsonSerializer(); "
        "      x.Serialize(s); "
        "      Console.WriteLine(\"ok\"); "
        "    catch "
        "      SerializationException => Console.WriteLine(\"SER\") "
        "    end; "
        "  end Write; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("ok\nSER\n"));
}

// The same rule reached the other way the sentence names — "as a component's
// `Serialize`": a class-typed COMPONENT whose value is a derived instance.
// The component's static type is the base, so the base's form would omit the
// derived class's own components; §9.8 raises instead.
//
// The component is an OWNED field (`public owned B: Base;`), and that shape is
// the point of the row. §9.8 *Synthesized `Serialize`* clause 2: "A `Weak<T>`
// field and a plain borrowing field are never written inline; each is written
// as a `$ref` to the tag of the object it references" — a PLAIN borrowing
// component never reaches the component's own `Serialize` at all, so the
// base's form is not written and §9.8's run-time type check is never reached.
// (With a plain borrowing field this row is GREEN on the base: the exception
// it sees comes from the graph guard's untagged `$ref`, identically on both
// arms — a row that is green on the base pins nothing.) An owned component is
// written inline, the component's own `Serialize` is called, and §9.8's rule
// applies.
//
// The program runs 200 turns: on the pre-fix compiler it prints
// "raised 0 / wrote 200" (the derived instance written in the base's form);
// with the fix it prints "raised 200 / wrote 0" (§9.8's
// `SerializationException`, once per turn).
BEZEL_TEST(codegen_serialization_run_time_type_check_8081,
           derived_instance_as_a_base_typed_component_raises_spec_9_8) {
    auto r = runAot(
        "module Conf; "
        "import System.Serialization; "
        "public class Base: ISerializable "
        "  public V: int := 1; "
        "  public constructor() end constructor; "
        "end Base; "
        "public class Derived: Base "
        "  public constructor() end constructor; "
        "end Derived; "
        "public class Holder: ISerializable "
        "  public owned B: Base; "
        "  public constructor(owned b: Base) B := b; end constructor; "
        "end Holder; "
        "public class Program "
        "  public static method Main() "
        "    var raised := 0; "
        "    var wrote := 0; "
        "    for var i in 0..<200 do "
        "      var d := new Derived(); "
        "      using var h := new Holder(move d); "
        "      try "
        "        using var s := new JsonSerializer(); "
        "        h.Serialize(s); "
        "        wrote := wrote + 1; "
        "      catch "
        "        SerializationException => raised := raised + 1; "
        "      end; "
        "    end for; "
        "    Console.WriteLine(\"raised\"); "
        "    Console.WriteLine(raised); "
        "    Console.WriteLine(\"wrote\"); "
        "    Console.WriteLine(wrote); "
        "  end Main; "
        "end Program;");
    BEZEL_EXPECT_TRUE(r.ran);
    BEZEL_EXPECT_EQ(r.stdoutText, std::string("raised\n200\nwrote\n0\n"));
}

}  // namespace
