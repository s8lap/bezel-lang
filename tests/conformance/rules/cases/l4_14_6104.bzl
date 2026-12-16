//! case: l4_14_6104
//! doc: stdlib
//! section: 4.14
//! title: the Range overload of OwningBuffer AsSpan remains admitted
//! rule: public method AsSpan(r: Range<int>): Span<T>;
//! cites: 4.14, 16.1
//! expect: run
//! stdout: 3
//! notes: Admitting twin at position 0 for #9439.
module Conf;
public class Program
  public static method Main()
    using var b := new OwningBuffer<int>(4);
    var s := b.AsSpan(1..3);
    Console.WriteLine(s.Length);
  end Main;
end Program;
