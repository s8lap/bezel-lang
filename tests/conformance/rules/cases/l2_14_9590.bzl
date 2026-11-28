//! case: l2_14_9590
//! doc: stdlib
//! section: 2.14
//! title: the IDeserializer surface is callable through an interface-typed receiver over a JSON array
//! rule: A concrete format implements them once
//! cites: 2.15, 26.5
//! expect: run
//! output: 1
//!   2
//! issue: 9572
//! notes: Harvested from the #9572 review (r43-rev-c211-9572, probe p_iface). Every call is a member of
//!   IDeserializer (stdlib 2.14: BeginArray, ReadInt, HasMoreElements, ReadUInt, EndArray) on an interface-typed
//!   receiver, which the #9572 check must keep admitting. Hand trace: input [1,2]; ReadInt reads the first
//!   element, 1; HasMoreElements is called and its value is discarded; ReadUInt reads the second element, 2. The
//!   value of HasMoreElements is not asserted: stdlib 2.14 leaves BeginArray's count form to the format. Same
//!   output on the base.
module Conf;

import System.Serialization;

public class Program
  public static method Main()
    using var d := new JsonDeserializer("[1,2]");
    var i: IDeserializer := d;
    _ := i.BeginArray();
    Console.WriteLine(i.ReadInt());
    _ := i.HasMoreElements();
    Console.WriteLine(i.ReadUInt());
    i.EndArray();
  end Main;
end Program;
