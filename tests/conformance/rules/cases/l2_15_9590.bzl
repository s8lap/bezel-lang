//! case: l2_15_9590
//! doc: stdlib
//! section: 2.15
//! title: the declared reads of a JsonDeserializer are admitted on the concrete class
//! rule: Both are ordinary classes implementing `ISerializer`/`IDeserializer`; they introduce no language feature.
//! cites: 2.14, 26.5
//! expect: run
//! stdout: a7
//! issue: 9572
//! notes: Harvested from the #9572 review (r43-rev-c211-9572, probe p_uf). The members called are exactly
//!   IDeserializer's (stdlib 2.14): BeginObject, ReadFieldName, ReadInt and EndObject on the concrete class. Hand
//!   trace: input {"a":7}; the field name is a, the value 7, printed a7. Admitting control for the #9572
//!   member-name check; same output on the base. (The review's Equals/GetHashCode lines are left out: they hit an
//!   unrelated lowering warning.)
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new JsonDeserializer("{\"a\":7}");
    _ := d.BeginObject();
    var f := d.ReadFieldName();
    var i := d.ReadInt();
    d.EndObject();
    Console.WriteLine($"{f}{i}");
  end Main;
end Program;
