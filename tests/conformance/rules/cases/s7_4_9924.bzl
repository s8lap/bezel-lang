//! case: s7_4_9924
//! doc: spec
//! section: 7.4
//! title: a lambda formed under a null test does not see the narrowing of a var local
//! rule: a test on a `var` local or a parameter does not reach a lambda formed under it,
//!   whether or not the body writes the variable
//! cites: 7.4, 22.6, 27.5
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
    const f := lambda() => a.RemoveAt(n);
    f();
  end Main;
end Program;
