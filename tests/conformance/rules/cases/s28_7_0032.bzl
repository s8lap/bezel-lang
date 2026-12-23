//! case: s28_7_0032
//! doc: spec
//! section: 28.7
//! title: an invocation of a closure that captures the borrow after the end
//! rule: The rule reaches five shapes that the one above leaves to run time: a borrow in another holder
//! cites: 28.7, 28.3.9, 28.3.12
//! expect: reject
//! diagnostic: `g`
//! issue: 7434
module Conf;

public sealed class Q
  public N: int := 1;
end Q;

public sealed class R
  public owned f: Q? := new Q();
  public property F: Q => f!;
  public method Take(): owned Q? => move f;
end R;

public class Program
  public static method Main()
    using var a := new R();
    var b := a.f!;
    var g := lambda() => b.N;
    var c := move a.f;
    c?.Dispose();
    Console.WriteLine(g());
  end Main;
end Program;
