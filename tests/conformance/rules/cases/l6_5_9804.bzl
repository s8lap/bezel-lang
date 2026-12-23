//! case: l6_5_9804
//! doc: stdlib
//! section: 6.5
//! title: Subscribe through IEvent reaches a user class implementation
//! rule: its `Subscribe` implements a method whose return is `owned`, so spec
//!   [§40.1](Bezel_Language_Spec.md#sec-scoped-callback-parameters) (*The
//!   callee's bound*) lets it keep the handler only by returning a forward on a
//!   source it owns
//! cites: 11.2, 40.1
//! expect: run
//! output: mine
//!   7
//!   end
//! issue: 10938
//! notes: rv-10910 c8/lit10938
module Conf;
import System;
import System.Threading;
public class T2: IEvent<int>
  private owned readonly _s: EventSource<int> := new EventSource<int>();
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription
    Console.WriteLine("mine");
    return _s.Subscribe(handler);
  end Subscribe;
  public method Go() _s.Raise(7); end Go;
end T2;
public class Program
  static method Use(e: IEvent<int>, t: T2)
    using var s := e.Subscribe(lambda(x) => Console.WriteLine(x));
    t.Go();
  end Use;
  public static method Main(): int
    using var t := new T2();
    Program.Use(t, t);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
