//! case: l2_15_9985
//! doc: stdlib
//! section: 2.15
//! title: a JSON type mismatch reports Line and Column and leaves Offset null
//! rule: `SerializationException` locates the fault through its declared surface — `Offset` for the binary format, `Line`/`Column` for JSON; the other format's properties are `null` on each instance
//! cites: 2.15, 9.8
//! expect: run
//! stdout: True True True
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe s11_values, JSON arm.
//!   The Y value on line 3 is a boolean where an int is read, a type mismatch, so
//!   SerializationException is raised; the JSON properties Line and Column are set (non-null)
//!   and the binary property Offset is null. Trace: Line = 3 (the offending token sits on the
//!   third line), Column non-null, Offset null.
module Conf;

import System.Serialization;

public record Pt(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    try
      var p := Json.Parse<Pt>("{\"X\": 1,\n\n  \"Y\": true}");
      Console.WriteLine("no fault");
    catch
      var e: SerializationException => Console.WriteLine($"{e.Offset = null} {e.Line = 3} {e.Column <> null}")
    end;
  end Main;
end Program;
