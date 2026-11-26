//! case: s7_4_9923
//! doc: spec
//! section: 7.4
//! title: the else branch of a null test does not narrow the tested int? variable
//! rule: `x <> null` or `x is not null` (narrowing the true branch)
//! cites: 7.4, 22.6
//! expect: reject
//! diagnostic: nullable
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
    if n <> null then
      Console.WriteLine("present");
    else
      a.RemoveAt(n);
    end;
  end Main;
end Program;
