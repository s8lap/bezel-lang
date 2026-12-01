//! case: s4_1_9901
//! doc: spec
//! section: 4.1
//! title: a case arm in a lambda whose when guard is a class value is rejected
//! rule: Conditions of `if`/`elif` and `while`, and a `case`/`catch` arm's `when` guard ([§19.4](#sec-guards)), require `bool`.
//! cites: 4.1, 19.4, 21.2
//! expect: reject
//! diagnostic: guard condition must be `bool`
//! issue: 10043
//! notes: Harvested from the #10043 review (rev-c25, probe p_lambda; written fresh from 4.1). The same requirement inside a lambda body: the case expression sits in the lambda, and its guard is a Box. One error ground. Accepting twin: s4_1_9905.
module Conf;
// trace: the guard `b` is a Box, so the arm is rejected at the guard, inside the lambda as anywhere

public class Box
  public constructor()
  end constructor;
end Box;

public class Program
  public static method Main()
    var b := new Box();
    var f := lambda(k: int): int => (case k of var t when b => 1, _ => 2);
    Console.WriteLine(f(3).ToString());
  end Main;
end Program;
