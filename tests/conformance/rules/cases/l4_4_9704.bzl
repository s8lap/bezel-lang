//! case: l4_4_9704
//! doc: stdlib
//! section: 4.4
//! title: an Array<Choice?> built with a null fill and one with a payload fill read back as specified
//! rule: Count = size, every slot = fill (#1375);
//! cites: 4.4, 7.2
//! expect: run
//! output: True
//!   9
//! notes: Harvested from rev-m121 (c4). The source looped 100 times for a leak hunt the corpus runner does
//!   not decide; one pass is kept. 
module Conf;
// trace: b: every slot = null, so b[1] is null: True. a: every slot = Shape.Sq(9), so a[2]! is Sq with s = 9, the Sq arm matches and prints 9 (the `_` arm is not taken).
public choice Shape
  Circle(r: int),
  Sq(s: long),
  Unit;
end Shape;
public class Program
  public static method Main(): int
    using var a := new Array<Shape?>(3, Shape.Sq(9L));
    using var b := new Array<Shape?>(3, null);
    Console.WriteLine(b[1] is null);
    case a[2]! of
      Sq(s) => Console.WriteLine(s),
      _ => Console.WriteLine("BAD")
    end case;
    return 0;
  end Main;
end Program;
