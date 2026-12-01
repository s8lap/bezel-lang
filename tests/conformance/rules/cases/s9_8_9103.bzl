//! case: s9_8_9103
//! doc: spec
//! section: 9.8
//! title: serialized optional omits null nullable components from the JSON text
//! rule: On write, if the component is a nullable `T?` whose value is null, the field is omitted (rather than written as `WriteNull`); otherwise it is written normally.
//! cites: 9.8, 2.15
//! expect: run
//! output: False False True True
//!   True False True True
//!   False True True True
//!   True True True True
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe o4_min_clean, JSON
//!   text only. R has two serialized-optional nullable components. A null one is omitted from
//!   the text (no field name), a non-null one is written normally. Trace by mask: 0 -> neither
//!   name; 1 -> A only; 2 -> B only; 3 -> both. The K and T components are never optional and
//!   are always written. Printed: has-A has-B per mask.
module Conf;

import System.Serialization;

public record R(A: string? serialized optional, B: int? serialized optional, K: int, T: string): ISerializable, IDeserializable;

public class Program
  public static method Main()
    for var mask in 0..<4 do
      var a: string? := null;
      var b: int? := null;
      if (mask & 1) <> 0 then a := "aa"; end;
      if (mask & 2) <> 0 then b := 5; end;
      var t := Json.ToText(new R(a, b, mask, "tt"));
      Console.WriteLine($"{t.Contains("\"A\"")} {t.Contains("\"B\"")} {t.Contains("\"K\"")} {t.Contains("\"T\"")}");
    end;
  end Main;
end Program;
