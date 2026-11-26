//! case: s35_10_9922
//! doc: spec
//! section: 35.10
//! title: a with over a record copies it, and a choice case is replaced by constructing the case anew
//! rule: A `with` over a choice-typed source is a compile error naming the remedy (construct the case anew).
//! cites: 9.5, 35.2
//! expect: run
//! output: 2
//!   2
//! notes: Harvested from the #9482 review (r43-rev-m201-9481-ff1). The accepting twin of s35_10_9920 and
//!   s35_10_9921: the same update spelled on a record is admitted (9.5), and the choice remedy is to
//!   build the case again. Both lines print 2.
module Conf;

public choice Shape
  Circle(Radius: int), Square(Side: int);
end Shape;

public record Disc(Radius: int);

public class Program
  public static method Main(): int
    var d := new Disc(1);
    var e := d with(Radius := 2);
    Console.WriteLine(e.Radius);
    var s: Shape := Shape.Circle(1);
    s := Shape.Circle(2);
    case s of
      Circle(var r) => Console.WriteLine(r),
      Square(_) => Console.WriteLine("square")
    end case;
    return 0;
  end Main;
end Program;
