//! case: s22_6_9920
//! doc: spec
//! section: 22.6
//! title: a narrowed int? is an int at Array.RemoveAt's non-nullable index parameter
//! rule: so a narrowed `d: Dog?` is exact at a `Dog` parameter and converts to an `Animal` or
//!   a `Dog?` one
//! cites: 22.6, 7.4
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
    a.RemoveAt(n);
    Console.WriteLine($"{a.Count}|{a[1]}");
  end Main;
end Program;
