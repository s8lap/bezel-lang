//! case: l4_14_6103
//! doc: stdlib
//! section: 4.14
//! title: OwningBuffer AsReadOnlySpan start takes a narrowed int? read
//! rule: public method AsReadOnlySpan(start: int): ReadOnlySpan<T>;
//! cites: 4.14, 22.6, 7.4
//! expect: run
//! stdout: 3
//! notes: Pins #9439.
module Conf;
public class Program
  private static method N(f: bool, k: int): int? if f then return k; end; return null; end N;

  public static method Main()
    var n: int? := Program.N(true, 1);
    if n = null then return; end;
    using var b := new OwningBuffer<int>(4);
    var s := b.AsReadOnlySpan(n);
    Console.WriteLine(s.Length);
  end Main;
end Program;
