//! case: s21_4_9905
//! doc: spec
//! section: 21.4
//! title: an inline-array int element into a string annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 15.1.2
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: [3]int iterates int values; int is not implicitly convertible to string (§5.1)

public class Program
  public static method Main()
    var a: [3]int := [1, 2, 3];
    for var x: string in a do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
