//! case: l2_15_9988
//! doc: stdlib
//! section: 2.15
//! title: a rethrown SerializationException keeps its JSON location through the outer catch
//! rule: The three properties are value-typed and copy out of a `catch` arm like any other snapshot state
//! cites: 2.15, 31.1
//! expect: run
//! output: inner True True True
//!   outer True True True
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe
//!   s7_rethrow_keeps_location, trimmed. The mismatch on line 3 raises with Line = 3, Column
//!   set, Offset null; the inner catch observes that, rethrows with a bare throw, and the
//!   outer catch observes the same values. Trace: both lines print True True True.
module Conf;

import System.Serialization;

public record Pt(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  static method Inner()
    try
      var p := Json.Parse<Pt>("{\n\"X\": 1,\n   \"Y\": \"no\"\n}");
    catch
      var e: SerializationException => do
        Console.WriteLine($"inner {e.Line = 3} {e.Column <> null} {e.Offset = null}");
        throw;
      end
    end;
  end Inner;
  public static method Main()
    try
      Inner();
    catch
      var e: SerializationException => Console.WriteLine($"outer {e.Line = 3} {e.Column <> null} {e.Offset = null}")
    end;
  end Main;
end Program;
