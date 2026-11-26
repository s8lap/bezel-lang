//! case: s7_4_9925
//! doc: spec
//! section: 7.4
//! title: a const copy formed from the narrowed value carries the fact into a lambda
//! rule: the remedy is a `const` copy, tested or formed from the narrowed value
//! cites: 7.4, 22.6, 27.5
//! expect: run
//! stdout: 2|30
//! issue: 2625
module Conf;

public class Program
  private static method Pick(f: bool, k: int): int?
    if f then return k; end;
    return null;
  end Pick;

  public static method Main()
    using var a := new Array<int>();
    a.Add(10);
    a.Add(20);
    a.Add(30);
    var n: int? := Pick(true, 1);
    if n = null then return; end;
    const t := n;
    const f := lambda() => a.RemoveAt(t);
    f();
    Console.WriteLine($"{a.Count}|{a[1]}");
  end Main;
end Program;
