//! case: s21_4_9914
//! doc: spec
//! section: 21.4
//! title: an inline-array int element converts to int and to long annotations
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 15.1.2
//! expect: run
//! stdout: 9
module Conf;
// trace: [3]int iterates int values 1, 2, 3; int to int is identity and int to long is in the table
// trace: (§5.1): 6 from the int loop, 3 iterations from the long loop

public class Program
  public static method Main()
    var a: [3]int := [1, 2, 3];
    var n := 0;
    for var x: int in a do
      n := n + x;
    end;
    for var y: long in a do
      n := n + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
