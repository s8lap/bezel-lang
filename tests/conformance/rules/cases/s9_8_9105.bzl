//! case: s9_8_9105
//! doc: spec
//! section: 9.8
//! title: serialized optional omits null choice, char, decimal, byte and record components
//! rule: On write, if the component is a nullable `T?` whose value is null, the field is omitted (rather than written as `WriteNull`); otherwise it is written normally.
//! cites: 9.8, 2.15
//! expect: run
//! output: False False False False False True
//!   True True True True True True
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe o5b, JSON text only
//!   (the binary leg of such components is #9944 and is not harvested). In the first record
//!   every optional component is null, so the text carries only K; in the second all are
//!   non-null, so each name appears. Trace: first line False False False False False True,
//!   second True True True True True True (S, I, Ch, D, B, K).
module Conf;

import System.Serialization;

public choice Sh: ISerializable, IDeserializable
  Circle(r: int), Dot;
end Sh;

public record In(Q: int): ISerializable, IDeserializable;

public record R(S: Sh? serialized optional, K: int, I: In? serialized optional, Ch: char? serialized optional, D: decimal? serialized optional, B: byte? serialized optional): ISerializable, IDeserializable;

public class Program
  static method Names(r: R): string
    var t := Json.ToText(r);
    return $"{t.Contains("\"S\"")} {t.Contains("\"I\"")} {t.Contains("\"Ch\"")} {t.Contains("\"D\"")} {t.Contains("\"B\"")} {t.Contains("\"K\"")}";
  end Names;
  public static method Main()
    Console.WriteLine(Names(new R(null, 1, null, null, null, null)));
    Console.WriteLine(Names(new R(Sh.Circle(4), 2, new In(3), 'x', 1.5m, byte(7))));
  end Main;
end Program;
