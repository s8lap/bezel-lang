//! case: s28_14_2718
//! doc: spec
//! section: 28.14
//! title: a constructor forward placed in an owned field is severed by this
//! rule: a call whose result is directly assigned to an `owned` field of `this` (form 3, or form 1 composed with its placement) [is] severed by `this`
//! cites: 28.14
//! expect: run
//! stdout: 200
//! issue: 9275
module Conf;

public class Counter2
  private _n: int := 0;
  public method Hit()
    _n := _n + 1;
  end Hit;
  public method Count(): int => _n;
end Counter2;

public class Child
  private scoped _h: () -> ();
  public constructor(scoped h: () -> ())
    _h := h;
  end constructor;
  public method Fire()
    _h();
  end Fire;
end Child;

public class Parent
  private owned _child: Child;
  public constructor(scoped h: () -> ())
    _child := new Child(h);
  end constructor;
  public method Fire()
    _child.Fire();
  end Fire;
end Parent;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var c := new Counter2();
      using var p := new Parent(lambda() => c.Hit());
      p.Fire();
      total := total + c.Count();
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
