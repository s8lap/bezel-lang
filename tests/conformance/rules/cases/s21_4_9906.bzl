//! case: s21_4_9906
//! doc: spec
//! section: 21.4
//! title: a LINQ Where over ints into a string annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 29.2
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: the Where result is IEnumerable<int>; int is not implicitly convertible to string (§5.1)

public class Program
  public static method Main()
    var a: Array<int> := [1, 2, 3];
    for var x: string in a.Where(lambda(v) => v > 1) do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
