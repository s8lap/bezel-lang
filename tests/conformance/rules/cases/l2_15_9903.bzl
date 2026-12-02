//! case: l2_15_9903
//! doc: stdlib
//! section: 2.15
//! title: TryReadNull is false before a non-null bool false, int 0 and float 0 in a hand-driven binary stream
//! rule: `TryReadNull()` consumes and returns `true` iff the next value is `null`.
//! cites: 2.14, 2.15
//! expect: run
//! output: True
//!  False False
//!  False 0
//!  False 0
//! issue: 9944
//! notes: Harvested from rev-m99 (cc_trynull_before_false_bool).
module Conf;
// trace: the stream is null, false, 0, 0.0; each TryReadNull answers whether THAT value is null: True for the null, then False with ReadBool false, False with ReadInt 0, False with ReadFloat 0 (shortest rendering `0`).
import System.Serialization;

public class Program
  public static method Main()
    using var s := new BinarySerializer();
    s.WriteNull();
    s.WriteBool(false);
    s.WriteInt(0);
    s.WriteFloat(0.0);
    using var bytes := s.ToBytes();
    using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());
    Console.WriteLine(d.TryReadNull());
    Console.WriteLine($"{d.TryReadNull()} {d.ReadBool()}");
    Console.WriteLine($"{d.TryReadNull()} {d.ReadInt()}");
    Console.WriteLine($"{d.TryReadNull()} {d.ReadFloat()}");
  end Main;
end Program;
