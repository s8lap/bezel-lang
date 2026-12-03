//! case: l2_14_5302
//! doc: stdlib
//! section: 2.14
//! title: an inferred local bound to a deserializer read and then reassigned reads back the second token
//! rule: method ReadString(): string;
//! cites: 28.7, 28.9
//! expect: run
//! output: [cd]
//!   [cd]
//!   [cd]
//! issue: 10228
//! notes: Sequential reads: ReadString yields `ab` then `cd`; the reassigned local
//!   holds `cd`. The leak itself (pre-fix) is a gtest-only oracle; the stdout
//!   is spec-decided.
module Conf;

import System.Serialization;

public class Program
  public static method Rd(d: IDeserializer): string
    var t := d.ReadString();
    t := d.ReadString();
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
