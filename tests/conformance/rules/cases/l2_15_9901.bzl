//! case: l2_15_9901
//! doc: stdlib
//! section: 2.15
//! title: a generic body calls Serialize on a `where T: ISerializable` value, and the output reads back
//! rule: `ISerializable` has a real instance method, so `ToText`/`ToBytes` reach
//!   `value.Serialize(s)` through their constraint and are user-writable Bezel.
//! cites: 2.15, 2.14, 14.2
//! expect: run
//! stdout: 36
//! notes: Pin for #9511 (found by the R43 F6 review of #2349): a user generic method
//!   `Wr<T>(value: T, s: ISerializer) where T: ISerializable` calls `value.Serialize(s)`. The
//!   stdlib sentence says the constraint reaches the real instance method; before the fix
//!   (0e8e288e2, staging) the compiler reported `no member Serialize on bare type parameter T`, so
//!   this row is red on the base and green on staging. The observation does not depend on the JSON
//!   text: the writer's output is parsed back with Json.Parse<Point>, so each Point(i, i+10)
//!   returns X+Y = 2i+10 and the three iterations total 10 + 12 + 14 = 36.
module Conf;

import System.Serialization;

public record Point(X: int, Y: int): ISerializable, IDeserializable;

public class Program
  public static method Wr<T>(value: T, s: ISerializer) where T: ISerializable
    value.Serialize(s);
  end Wr;

  public static method Main()
    var total := 0;
    for var i in 0 ..< 3 do
      using var s := new JsonSerializer();
      Wr(new Point(i, i + 10), s);
      var p := Json.Parse<Point>(s.ToString());
      total := total + p.X + p.Y;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
