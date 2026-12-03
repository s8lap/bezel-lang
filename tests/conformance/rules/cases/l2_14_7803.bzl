//! case: l2_14_7803
//! doc: stdlib
//! section: 2.14
//! title: a string read from a deserializer equals the string written; the next read is the next token
//! rule: Agent: reads the same tokens back. Mirror of ISerializer.
//! cites: 2.14
//! expect: run
//! stdout: eq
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
    if d.ReadString() = "ab" then
      Console.WriteLine("eq");
    end if;
    var u := d.ReadString();
    Console.WriteLine(u);
  end Main;
end Program;
