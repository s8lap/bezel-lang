//! case: l2_15_9986
//! doc: stdlib
//! section: 2.15
//! title: a binary truncation reports Offset and leaves Line and Column null
//! rule: `SerializationException` locates the fault through its declared surface — `Offset` for the binary format, `Line`/`Column` for JSON; the other format's properties are `null` on each instance
//! cites: 2.15, 9.8
//! expect: run
//! stdout: True
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe s11_values, binary
//!   arm. Every strict prefix of a serialized Pt is truncated input, so it raises
//!   SerializationException; the binary property Offset is set and the JSON properties Line
//!   and Column are null. Trace: the loop visits every cut in 1..blob.Length-1 and prints True
//!   once per cut that raised with Offset set and Line and Column null; the final line is the
//!   count of such cuts compared with blob.Length - 1.
module Conf;

import System.Serialization;

public record Pt(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    using var blob := Binary.ToBytes(new Pt(1, 2));
    var good := 0;
    for var cut in 1..<blob.Length do
      using var b := new OwningBuffer<byte>(cut);
      for var i in 0..<cut do
        b[i] := blob[i];
      end;
      try
        var q := Binary.Parse<Pt>(b.AsReadOnlySpan());
      catch
        var e: SerializationException => do
          if e.Offset <> null and e.Line = null and e.Column = null then good := good + 1; end;
        end
      end;
    end;
    Console.WriteLine(good = blob.Length - 1);
  end Main;
end Program;
