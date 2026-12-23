//! case: l6_5_9805
//! doc: stdlib
//! section: 6.5
//! title: Subscribe through IEvent dispatches to the override of a derived class
//! rule: its `Subscribe` implements a method whose return is `owned`, so spec
//!   [§40.1](Bezel_Language_Spec.md#sec-scoped-callback-parameters) (*The
//!   callee's bound*) lets it keep the handler only by returning a forward on a
//!   source it owns
//! cites: 11.2, 40.1
//! expect: run
//! output: D
//!   1
//!   D
//!   2
//!   end
//! issue: 10938
//! notes: rv-10910 c8/override
module Conf;
import System;
import System.Threading;
public class T2: IEvent<int>
  public owned readonly S: EventSource<int> := new EventSource<int>();
  public virtual method Subscribe(scoped handler: (int) -> ()): owned Subscription
    Console.WriteLine("T2"); return S.Subscribe(handler);
  end Subscribe;
end T2;
public class D: T2
  public override method Subscribe(scoped handler: (int) -> ()): owned Subscription
    Console.WriteLine("D"); return S.Subscribe(handler);
  end Subscribe;
end D;
public class E: D end E;

public class Program

  public static method Main(): int
    using var a := new D(); var e: IEvent<int> := a; using var s := e.Subscribe(lambda(x) => Console.WriteLine(x)); a.S.Raise(1);
    using var b := new E(); var t: T2 := b; e := t; using var s2 := e.Subscribe(lambda(x) => Console.WriteLine(x)); b.S.Raise(2);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
