//! case: s28_7_0016
//! doc: spec
//! section: 28.7
//! title: a use after the scope of the local that took the value ends
//! rule: or the disposal at the end of the binding's scope, by whatever exit the scope is left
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
    do
      var c := move a.f;
      Console.WriteLine("taken");
    end;
    Console.WriteLine(b.N);
  end Main;
end Program;
