//! case: l4_14_6102
//! doc: stdlib
//! section: 4.14
//! title: both start and length of OwningBuffer AsSpan may be narrowed int? reads
//! rule: public method AsSpan(start: int, length: int): Span<T>;
//! cites: 4.14, 22.6, 7.4
//! expect: run
//! stdout: 2
//! notes: Pins #9439.
module Conf;
public class Program
  private static method N(f: bool, k: int): int? if f then return k; end; return null; end N;

  public static method Main()
    var st: int? := Program.N(true, 1);
    if st = null then return; end;
    var ln: int? := Program.N(true, 2);
    if ln = null then return; end;
    using var b := new OwningBuffer<int>(4);
    var s := b.AsSpan(st, ln);
    Console.WriteLine(s.Length);
  end Main;
end Program;
