//! case: l2_14_7901
//! doc: stdlib
//! section: 2.14
//! title: a deserializer string local passed to a plain parameter and then returned keeps its length and value
//! rule: Agent: reads the same tokens back. Mirror of ISerializer.
//! cites: 2.14
//! expect: run
//! output: 2
//!   [ab]
//!   2
//!   [ab]
//!   2
//!   [ab]
module Conf;

import System.Serialization;

public class Program
  static method Len(x: string): int
    return x.Length;
  end Len;

  public static method Rd(d: IDeserializer): string
    var t := d.ReadString();
    var n := Len(t);
    Console.WriteLine($"{n}");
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
