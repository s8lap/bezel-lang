//! case: l2_15_9980
//! doc: stdlib
//! section: 2.15
//! title: a lenient binary deserializer skips unknown record, string, double, bool and choice
//!   fields
//! rule: When set, the deserializer skips an unrecognized field's value
//! cites: 2.15, 2.14, 9.8
//! expect: run
//! stdout: 1 2 1 2 77
//! notes: Harvested from the #9568/#9509 review (r43-rev-c306-f6bin, probe p2 lenient half, trimmed
//!   to one pass). Wide's wire form has six fields Narrow does not declare (nested records,
//!   string, double, bool, choice); with ignoreUnknownFields set the Narrow reader skips each
//!   value including nested structure and continues, so two back-to-back Narrow reads and a
//!   trailing int see 1 2, 1 2 and 77. Trace: Narrow gets X = 1, Y = 2 from each Wide; the
//!   trailing WriteInt(77) is read by ReadInt.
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
    w.Serialize(s);
    s.WriteInt(77);
    using var bytes := s.ToBytes();
    using var d := new BinaryDeserializer(bytes.AsReadOnlySpan(), true);
    var q := Narrow.Deserialize(d);
    var q2 := Narrow.Deserialize(d);
    var t := d.ReadInt();
    Console.WriteLine($"{q.X} {q.Y} {q2.X} {q2.Y} {t}");
  end Main;
end Program;
