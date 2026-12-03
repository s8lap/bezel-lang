//! case: l2_14_7802
//! doc: stdlib
//! section: 2.14
//! title: strings read from a deserializer and handed to a method and a field read back in order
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
  public static method Main()
    using var s := new BinarySerializer();
    s.WriteString("ab");
    s.WriteString("cd");
    using var bytes := s.ToBytes();
    using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());
    var k := new Keeper();
    k.Set(d.ReadString());
    var k2 := new Keeper();
    k2._s := d.ReadString();
    Console.WriteLine($"[{k.Get()}{k2.Get()}]");
  end Main;
end Program;
