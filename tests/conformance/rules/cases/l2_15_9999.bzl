//! case: l2_15_9999
//! doc: stdlib
//! section: 2.15
//! title: a lenient JSON read of a 300000-deep unknown field raises SerializationException
//! rule: Malformed input, type mismatches (a `ReadInt` when the next token is a string), and depth-limit violations raise `SerializationException`
//! cites: 2.15, 2.14
//! expect: run
//! stdout: caught
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe d1_deep_skip_stack,
//!   the caught arms only (the exact 63/64 boundary and the root-depth convention are not
//!   decided by the stdlib, so no boundary is asserted). Skipping a 300000-deep array inside
//!   an unknown field exceeds the default MaxDepth of 64, a depth-limit violation, so it
//!   raises SerializationException and the process neither overflows the stack nor decodes.
//!   Base before #9510 segfaulted.
module Conf;

import System.Serialization;

public record Pt(X: int): ISerializable, IDeserializable;

public class Program
  public static method Main()
    var lenient := new JsonOptions(false, 2, false, true, 64);
    var doc := "{\"X\": 1, \"junk\": " + string.Repeat("[", 300000) + string.Repeat("]", 300000) + "}";
    try
      var p := Json.Parse<Pt>(doc, lenient);
      Console.WriteLine($"ok {p.X}");
    catch
      var e: SerializationException => Console.WriteLine("caught")
    end;
  end Main;
end Program;
