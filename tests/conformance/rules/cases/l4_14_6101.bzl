//! case: l4_14_6101
//! doc: stdlib
//! section: 4.14
//! title: a narrowed int? is the int it denotes at OwningBuffer AsSpan start
//! rule: public method AsSpan(start: int): Span<T>;
//! cites: 4.14, 22.6, 7.4
//! expect: run
//! stdout: 3
//! notes: Pins #9439: the argument at an int parameter is its non-nullable type when narrowed
//!   (spec 22.6).
module Conf;
public class Program
  private static method N(f: bool, k: int): int? if f then return k; end; return null; end N;

  public static method Main()
    var n: int? := Program.N(true, 1);
    using var b := new OwningBuffer<int>(4);
    if n <> null then
      var s := b.AsSpan(n);
      Console.WriteLine(s.Length);
    end if;
  end Main;
end Program;
