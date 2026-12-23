//! case: l6_5_9806
//! doc: stdlib
//! section: 6.5
//! title: a user class may implement IEvent of unit and be subscribed through it
//! rule: its `Subscribe` implements a method whose return is `owned`, so spec
//!   [§40.1](Bezel_Language_Spec.md#sec-scoped-callback-parameters) (*The
//!   callee's bound*) lets it keep the handler only by returning a forward on a
//!   source it owns
//! cites: 11.2, 40.1
//! expect: run
//! output: V
//!   u
//!   end
//! issue: 10938
//! notes: rv-10910 c8/unitpay
module Conf;
import System;
import System.Threading;
public class V: IEvent<()>
  public owned readonly S: EventSource<()> := new EventSource<()>();
  public method Subscribe(scoped handler: (()) -> ()): owned Subscription
    Console.WriteLine("V"); return S.Subscribe(handler);
  end Subscribe;
end V;

public class Program

  public static method Main(): int
    using var v := new V(); var e: IEvent<()> := v; using var s := e.Subscribe(lambda(x) => Console.WriteLine("u")); v.S.Raise(());
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
