//! case: s21_4_9904
//! doc: spec
//! section: 21.4
//! title: a long range element into an int annotation is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! issue: 9924
module Conf;
// trace: 1L..h is a Range<long>; its element long is not implicitly convertible to int (§5.1 table)

public class Program
  public static method Main()
    var h: long := 3L;
    for var i: int in 1L..h do
      Console.WriteLine(i);
    end;
  end Main;
end Program;
