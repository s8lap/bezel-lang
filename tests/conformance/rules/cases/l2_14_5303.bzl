//! case: l2_14_5303
//! doc: stdlib
//! section: 2.14
//! title: an inferred local bound to a deserializer read and then written by a lambda reads back that value
//! rule: method ReadString(): string;
//! cites: 28.7, 28.9
//! expect: run
//! output: [zz]
//!   [zz]
//!   [zz]
//! issue: 10228
//! notes: The lambda assigns `zz` to the captured local, which the method returns.
//!   Leak-only on the pre-fix base.
module Conf;

import System.Serialization;

public class Program
  public static method Rd(d: IDeserializer): string
    var t := d.ReadString();
    var f := lambda() => do t := "zz"; end;
    f();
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
