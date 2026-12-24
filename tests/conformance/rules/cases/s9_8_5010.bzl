//! case: s9_8_5010
//! doc: spec
//! section: 9.8
//! title: a class's auto-property is written under its serialized name
//! rule: The serialized components of a class are its `owned` and value-typed
//!   fields and auto-properties, its `Shared<T>` and `Weak<T>` fields, and its
//!   plain borrowing reference fields, in declaration order. … A `serialized`
//!   clause on a positional field, an auto-property, an enum constant, a choice
//!   case, or a choice payload field … customizes this. `serialized "<name>"` —
//!   the component is serialized and deserialized under `<name>` instead of its
//!   declared identifier.
//! cites: 9.8
//! expect: run
//! stdout: {"t":3}
//! notes: the class's auto-property site of the rule s9_8_0011 pins for a
//!   record's component.
module Conf;
import System;
import System.Serialization;
public class Bag: ISerializable
  public property Tag: int serialized "t";
  public constructor(tag: int) Tag := tag; end constructor;
end Bag;
public class Program
  public static method Main(): int
    using var b := new Bag(3);
    using var s := new JsonSerializer();
    b.Serialize(s);
    Console.WriteLine(s.ToString());
    return 0;
  end Main;
end Program;
