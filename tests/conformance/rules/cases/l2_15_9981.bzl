//! case: l2_15_9981
//! doc: stdlib
//! section: 2.15
//! title: the default binary deserializer raises on an unknown record field
//! rule: A field present in the input that matches no declared component of the target type is, by default, a `SerializationException`
//! cites: 2.15, 9.8
//! expect: run
//! stdout: caught
//! notes: Harvested from the #9509 review (r43-rev-c306-f6bin, probe p2 strict half). The same Wide
//!   payload as the lenient twin l2_15_9980, but the deserializer is built without
//!   ignoreUnknownFields (default false), so the first field Narrow does not declare raises
//!   SerializationException; the catch prints the word. Red on the base before #9509 (the base
//!   skipped silently); green now.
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
    using var d := new BinaryDeserializer(bytes.AsReadOnlySpan());
    try
      var q := Narrow.Deserialize(d);
      Console.WriteLine($"no fault {q.X}");
    catch SerializationException =>
      Console.WriteLine("caught");
    end;
  end Main;
end Program;
