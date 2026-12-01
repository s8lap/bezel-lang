//! case: s21_2_9931
//! doc: spec
//! section: 21.2
//! title: a call of a method that returns nothing as the condition of an if statement is rejected
//! rule: The condition must be `bool`.
//! cites: 21.2, 4.1
//! expect: reject
//! diagnostic: must be `bool`
//! issue: 10026
//! notes: Harvested from the #10026 review (rev-m35, probe a_void_if; written fresh
//!   from 21.2). A method with no return type yields the unit value, which is not bool (4.1); the
//!   if condition must be bool. Before the fix this miscompiled silently. Admitting twin:
//!   s21_2_9932.
module Conf;
// trace: Nop() declares no result, so `if b.Nop() then` has a non-bool condition and is rejected

public class Box
  public method Nop()
  end Nop;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    if b.Nop() then
      Console.WriteLine("x");
    end if;
  end Main;
end Program;
