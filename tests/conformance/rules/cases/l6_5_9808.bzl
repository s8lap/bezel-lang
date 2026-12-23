//! case: l6_5_9808
//! doc: stdlib
//! section: 6.5
//! title: one Array of IEvent holds a user implementation and an EventSource
//! rule: its `Subscribe` implements a method whose return is `owned`, so spec
//!   [§40.1](Bezel_Language_Spec.md#sec-scoped-callback-parameters) (*The
//!   callee's bound*) lets it keep the handler only by returning a forward on a
//!   source it owns
//! cites: 11.2, 40.1
//! expect: run
//! output: T2
//!   1
//!   2
//!   end
//! issue: 10938
//! notes: rv-10910 c8/coll
module Conf;
import System;
import System.Threading;
import System.Collections.Generic;
public class T2: IEvent<int>
  public owned readonly S: EventSource<int> := new EventSource<int>();
  public virtual method Subscribe(scoped handler: (int) -> ()): owned Subscription
    Console.WriteLine("T2"); return S.Subscribe(handler);
  end Subscribe;
end T2;

public class Program

  public static method Main(): int
    using var a := new T2(); using var r := new EventSource<int>(); var es: Array<IEvent<int>> := [a, r];
    for var e in es do using var s := e.Subscribe(lambda(x) => Console.WriteLine(x)); a.S.Raise(1); r.Raise(2); end for;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
