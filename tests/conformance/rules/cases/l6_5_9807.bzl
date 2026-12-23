//! case: l6_5_9807
//! doc: stdlib
//! section: 6.5
//! title: an exception thrown by a user Subscribe reaches the caller of the interface call
//! rule: its `Subscribe` implements a method whose return is `owned`, so spec
//!   [§40.1](Bezel_Language_Spec.md#sec-scoped-callback-parameters) (*The
//!   callee's bound*) lets it keep the handler only by returning a forward on a
//!   source it owns
//! cites: 11.2, 40.1
//! expect: run
//! output: no
//!   end
//! issue: 10938
//! notes: rv-10910 c8/throws
module Conf;
import System;
import System.Threading;
public class Tw: IEvent<int>
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription
    throw new InvalidOperationException("no");
  end Subscribe;
end Tw;

public class Program

  public static method Main(): int
    using var a := new Tw(); var e: IEvent<int> := a;
    for var i in 1..50 do
      var p := "z" + i.ToString();
      try using var s := e.Subscribe(lambda(x) => Console.WriteLine(p)); catch ex: InvalidOperationException => do if i = 50 then Console.WriteLine(ex.Message); end if; end; end;
    end for;
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
