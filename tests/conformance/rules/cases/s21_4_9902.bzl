//! case: s21_4_9902
//! doc: spec
//! section: 21.4
//! title: a nullable element into a non-nullable annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 7.2
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: Array<int?> yields int?; int? is not implicitly convertible to int (§5.1 nullable conversions
// trace: only lift T to T?)

public class Program
  public static method Main()
    var a := new Array<int?>();
    a.Add(1);
    for var x: int in a do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
