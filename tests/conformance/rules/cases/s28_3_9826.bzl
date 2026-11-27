//! case: s28_3_9826
//! doc: spec
//! section: 28.3
//! title: a fresh class minted by a lambda at a bare-type-parameter function slot is rejected
//! rule: a fresh frame is an owned production, rejected at the return path (Calls
//!   mint clause 7, §28.3 v0.360); a lambda at a slot whose declared return is a bare
//!   type parameter takes the callee-side admission, so `new Box(..)` at R = Box is refused
//! expect: reject
//! diagnostic: produces a fresh owned value
//! issue: 9539
module Conf;

public class Box
  public Age: int;
  public constructor(a: int) Age := a; end constructor;
end Box;

public class Helper
  public method Ap<T, R>(x: T, f: (T) -> R): R
    return f(x);
  end Ap;
end Helper;

public class Program
  public static method Main()
    var h: Helper? := new Helper();
    var b: Box? := h?.Ap(7, lambda(v: int) => new Box(v * 2));
    Console.WriteLine(b!.Age);
  end Main;
end Program;
