//! case: l4_14_6106
//! doc: stdlib
//! section: 4.14
//! title: an un-narrowed int? is not admissible at OwningBuffer AsSpan start
//! rule: public method AsSpan(start: int): Span<T>;
//! cites: 4.14, 5.1, 7.3
//! expect: reject
//! diagnostic: nullable
//! notes: Pins #9439; admitting twins: the narrowed and plain-int cases.
module Conf;
public class Program
  public static method Main()
    var n: int? := null;
    using var b := new OwningBuffer<int>(4);
    var s := b.AsSpan(n);
    Console.WriteLine(s.Length);
  end Main;
end Program;
