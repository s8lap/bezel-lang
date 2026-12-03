//! case: l2_14_7801
//! doc: stdlib
//! section: 2.14
//! title: a string read from a deserializer and returned through a call keeps its value (ReadString, #10193)
//! rule: Agent: reads the same tokens back. Mirror of ISerializer.
//! cites: 2.14
//! expect: run
//! stdout: [abcd]
module Conf;

import System.Serialization;

public class Keeper
  public _s: string := "";
  public method Set(x: string)
    this._s := x;
  end Set;
  public method Get(): string
    return this._s;
  end Get;
end Keeper;

public class Program
  public static method Rd(d: IDeserializer): string
    return d.ReadString();
  end Rd;
  public static method Main()
    using var s := new BinarySerializer();
    s.WriteString("ab");
    s.WriteString("cd");
    using var bytes := s.ToBytes();
    using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());
    var t := Rd(d);
    var u := d.ReadString();
    Console.WriteLine($"[{t}{u}]");
  end Main;
end Program;
