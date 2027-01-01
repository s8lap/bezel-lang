//! case: s39_2_7989
//! doc: spec
//! section: 39.2
//! title: an owned parameter of type `T` may not be read after its transfer, at any type
//! rule: a use of an owned `x: T` after `x` itself was consumed or disposed
//! cites: 39.2, 36.2
//! expect: reject
//! diagnostic: consumed
//! issue: 11645
module Conf;

public class Program
  static method Sink<T>(owned x: T): int => 1;

  static method Go<T>(owned x: T): int
    var n := Sink<T>(move x);
    var y := x;
    return n;
  end Go;

  public static method Main()
    Console.WriteLine(Go<int>(3));
  end Main;
end Program;
