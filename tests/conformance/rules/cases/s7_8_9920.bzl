//! case: s7_8_9920
//! doc: spec
//! section: 7.8
//! title: the null-forgiving operator makes an int? an int at Array.RemoveAt
//! rule: The result is the non-nullable form of the expression.
//! cites: 7.8, 22.6
//! expect: run
//! stdout: 2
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
    a.RemoveAt(n!);
    Console.WriteLine(a.Count);
  end Main;
end Program;
