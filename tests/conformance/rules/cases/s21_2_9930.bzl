//! case: s21_2_9930
//! doc: spec
//! section: 21.2
//! title: a class instance as the condition of an if statement is rejected
//! rule: The condition must be `bool`.
//! cites: 21.2, 4.1
//! expect: reject
//! diagnostic: must be `bool`
//! issue: 10026
//! notes: Harvested from the #10026 review (rev-m35; written fresh from 21.2). A class instance is not
//!   a bool and the spec gives no implicit conversion to bool (4.1), so `if b then` is rejected with
//!   the 21.2 diagnostic; before the fix codegen aborted. Admitting twin: s21_2_9932.
module Conf;
// trace: b is a Box (a class); the if condition must be bool and a Box is not, so the file is rejected

public class Box
end Box;

public class Program
  public static method Main()
    var b := new Box();
    if b then
      Console.WriteLine("x");
    end if;
  end Main;
end Program;
