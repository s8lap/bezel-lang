//! case: l2_14_7903
//! doc: stdlib
//! section: 2.14
//! title: a deserializer string local returned on two branches reads back the first token on both
//! rule: Agent: reads the same tokens back. Mirror of ISerializer.
//! cites: 2.14
//! expect: run
//! output: a
//!   [ab]
//!   b
//!   [ab]
//!   b
//!   [ab]
module Conf;

import System.Serialization;

public class Program
  public static method Rd(d: IDeserializer, f: bool): string
    var t := d.ReadString();
    if f then
      Console.WriteLine("a");
      return t;
    else
      Console.WriteLine("b");
      return t;
    end if;
  end Rd;

  public static method Main(): int
    for var i in 0..<3 do
      using var s := new BinarySerializer();
      s.WriteString("ab");
      s.WriteString("cd");
      s.WriteInt(7);
      using var bytes := s.ToBytes();
      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());
      Console.WriteLine($"[{Rd(d, i < 1)}]");
    end for;
    return 0;
  end Main;
end Program;
