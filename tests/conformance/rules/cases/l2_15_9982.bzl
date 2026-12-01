//! case: l2_15_9982
//! doc: stdlib
//! section: 2.15
//! title: a lenient binary read of every truncated prefix of a payload raises, only the whole
//!   payload decodes
//! rule: Malformed input, type mismatches (a `ReadInt` when the next token is a string), and depth-limit violations raise `SerializationException`
//! cites: 2.15, 9.8
//! expect: run
//! stdout: 1 True
//! notes: Harvested from the #9568 review (r43-rev-c306-f6bin, probe p3 lenient arm, one round).
//!   The lenient Narrow reader walks the whole record including the skipped fields; every
//!   strict prefix of the payload is malformed (truncated) input and must raise
//!   SerializationException, never decode or crash. Trace: cuts 0..n are n + 1 reads; only cut
//!   = n decodes (ok = 1) and the other n raise (caught = n is True). The byte count n is not
//!   printed, so no wire-size is assumed.
module Conf;

import System.Serialization;

public record Leaf(A: int, B: string): ISerializable, IDeserializable;
public record Deep(L: Leaf, K: int, M: Leaf): ISerializable, IDeserializable;
public choice Msg: ISerializable, IDeserializable
  Note(text: string, n: int), Ping;
end Msg;
public record Wide(X: int, E1: Deep, E2: string, E3: double, E4: bool, E5: Msg, Y: int, E6: Leaf): ISerializable, IDeserializable;
public record Narrow(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var w := new Wide(1, new Deep(new Leaf(5, "fi" + "ve"), 6, new Leaf(7, "se" + "ven")),
                      "ex" + "tra", 2.5, true, Msg.Note("no" + "te", 3), 2, new Leaf(8, "ei" + "ght"));
    using var s := new BinarySerializer();
    w.Serialize(s);
    using var bytes := s.ToBytes();
    var n := bytes.Length;
    var ok := 0;
    var caught := 0;
    var cut := 0;
    while cut <= n do
      using var d := new BinaryDeserializer(bytes.AsReadOnlySpan(0, cut), true);
      try
        var q := Narrow.Deserialize(d);
        ok := ok + 1;
      catch SerializationException =>
        caught := caught + 1;
      end;
      cut := cut + 1;
    end;
    Console.WriteLine($"{ok} {caught = n}");
  end Main;
end Program;
