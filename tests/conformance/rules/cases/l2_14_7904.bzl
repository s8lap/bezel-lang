//! case: l2_14_7904
//! doc: stdlib
//! section: 2.14
//! title: a string read via a BinaryDeserializer receiver into an inferred local reads back the first token
//! rule: Agent: reads the same tokens back. Mirror of ISerializer.
//! cites: 2.14
//! expect: run
//! output: [ab]
//!   [ab]
//!   [ab]
module Conf;

import System.Serialization;

public class Program
  public static method Rd(d: BinaryDeserializer): string
    var t := d.ReadString();
    return t;
  end Rd;

  public static method Main(): int
    for var i in 0..<3 do
      using var s := new BinarySerializer();
      s.WriteString("ab");
      s.WriteString("cd");
      s.WriteInt(7);
      using var bytes := s.ToBytes();
      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());
      Console.WriteLine($"[{Rd(d)}]");
    end for;
    return 0;
  end Main;
end Program;
