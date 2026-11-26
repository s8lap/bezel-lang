//! case: s35_10_9921
//! doc: spec
//! section: 35.10
//! title: a with over a freshly constructed choice case is a compile error
//! rule: A `with` over a choice-typed source is a compile error naming the remedy (construct the case anew).
//! cites: 9.5, 3.1
//! expect: reject
//! diagnostic: choice-typed
//! notes: Harvested from the #9482 review (r43-rev-m201-9481-ff1, #9482 family). The source is a case
//!   constructor call of choice type, not a local. Accepting twin: s35_10_9922.
module Conf;

public choice Shape
  Circle(Radius: int), Square(Side: int);
end Shape;

public class Program
  public static method Main(): int
    var t := Shape.Square(3) with(Side := 4);
    return 0;
  end Main;
end Program;
