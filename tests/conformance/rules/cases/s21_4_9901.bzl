//! case: s21_4_9901
//! doc: spec
//! section: 21.4
//! title: long element into an int annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: Array<long> yields long; long is not implicitly convertible to int (§5.1 table: long converts
// trace: only to float, double, decimal)

public class Program
  public static method Main()
    var a: Array<long> := [1L, 2L];
    for var x: int in a do
      Console.WriteLine(x);
    end;
  end Main;
end Program;
