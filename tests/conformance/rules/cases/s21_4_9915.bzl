//! case: s21_4_9915
//! doc: spec
//! section: 21.4
//! title: range elements convert to long, double and int annotations by the table
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! stdout: 15
module Conf;
// trace: 1..3 has int elements, 1L..hi long elements; int converts to long and double and long is the
// trace: identity for the long range (§5.1): 6 + 3 + 3 + 3 = 15

public class Program
  public static method Main()
    var n: long := 0;
    for var i: long in 1..3 do
      n := n + i;
    end;
    for var i: double in 1..3 do
      n := n + 1;
    end;
    for var i: int in 1..3 do
      n := n + 1;
    end;
    var hi: long := 3L;
    for var i: long in 1L..hi do
      n := n + 1;
    end;
    Console.WriteLine(n);
  end Main;
end Program;
