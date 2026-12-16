//! case: l4_14_6105
//! doc: stdlib
//! section: 4.14
//! title: OwningBuffer AsSpan start and length take plain ints
//! rule: public method AsSpan(start: int, length: int): Span<T>;
//! cites: 4.14
//! expect: run
//! stdout: 2
//! notes: Admitting twin of the #9439 rejection.
module Conf;
public class Program
  public static method Main()
    using var b := new OwningBuffer<int>(4);
    var s := b.AsSpan(1, 2);
    Console.WriteLine(s.Length);
  end Main;
end Program;
