//! case: s28_7_0015
//! doc: spec
//! section: 28.7
//! title: a use after the local that took the value is disposed
//! rule: The value at a place is disposed by an explicit `Dispose()` or direct `DisposeAsync()` of the binding or field, a discard of the binding
//! cites: 28.7, 28.3.9, 28.3.12
//! expect: reject
//! diagnostic: `b`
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
    var c := move a.f;
    c?.Dispose();
    Console.WriteLine(b.N);
  end Main;
end Program;
