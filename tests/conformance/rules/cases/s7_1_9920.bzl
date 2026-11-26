//! case: s7_1_9920
//! doc: spec
//! section: 7.1
//! title: an un-narrowed int? is rejected at Array.RemoveAt's non-nullable index parameter
//! rule: A non-nullable reference type implicitly converts to its nullable form. The reverse
//!   requires a null check or `!`.
//! cites: 7.1, 7.2, 5.1, 22.6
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
    a.RemoveAt(n);
  end Main;
end Program;
