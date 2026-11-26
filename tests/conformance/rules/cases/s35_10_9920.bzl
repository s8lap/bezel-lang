//! case: s35_10_9920
//! doc: spec
//! section: 35.10
//! title: a with over a choice-typed local is a compile error
//! rule: A `with` over a choice-typed source is a compile error naming the remedy (construct the case anew).
//! cites: 9.5, 3.1
//! expect: reject
//! diagnostic: choice-typed
//! notes: Harvested from the #9482 review (r43-rev-m201-9481-ff1, probe p15). The source is choice-typed, and
//!   35.10 makes that a compile error whatever the named field is. Accepting twin: s35_10_9922.
module Conf;

public choice Shape
  Circle(Radius: int), Square(Side: int);
end Shape;

public class Program
  public static method Main(): int
    var s: Shape := Shape.Circle(1);
    var t := s with(Radius := 2);
    return 0;
  end Main;
end Program;
