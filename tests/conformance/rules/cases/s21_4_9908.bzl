//! case: s21_4_9908
//! doc: spec
//! section: 21.4
//! title: an int element into a uint annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: int to uint crosses signedness at the same width: never implicit (§5.1)

public class Program
  public static method Main()
    var a: Array<int> := [1, 2];
    for var x: uint in a do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
