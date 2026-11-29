//! case: s21_4_9911
//! doc: spec
//! section: 21.4
//! title: an int element widens into a long annotation with its value preserved
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! stdout: 4000000000
module Conf;
// trace: Array<int> yields int; int converts implicitly to long (§5.1 table), so the loop variable holds
// trace: 2000000000 at long width and the sum is 4000000000

public class Program
  public static method Main()
    var a: Array<int> := [2000000000, 2000000000];
    var n: long := 0;
    for var x: long in a do
      n := n + x;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
