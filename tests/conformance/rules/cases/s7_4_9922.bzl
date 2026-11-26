//! case: s7_4_9922
//! doc: spec
//! section: 7.4
//! title: a narrowing is invalidated by reassignment from an int?-typed call
//! rule: the variable is reassigned from a nullable-typed expression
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
    if n = null then return; end;
    n := Pick(false, 0);
    a.RemoveAt(n);
  end Main;
end Program;
