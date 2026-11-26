//! case: s22_6_9921
//! doc: spec
//! section: 22.6
//! title: a narrowed int? under `and` is an int at Array.IndexOf's startIndex
//! rule: so a narrowed `d: Dog?` is exact at a `Dog` parameter and converts to an `Animal` or
//!   a `Dog?` one
//! cites: 22.6, 7.4
//! expect: run
//! stdout: and-ok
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
    var n: int? := Pick(true, 2);
    if n <> null and a.IndexOf(30, n) = 2 then
      Console.WriteLine("and-ok");
    end;
  end Main;
end Program;
