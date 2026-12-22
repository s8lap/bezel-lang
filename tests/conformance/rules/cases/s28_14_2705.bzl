//! case: s28_14_2705
//! doc: spec
//! section: 28.14
//! title: a user IEvent<T> that wraps an owned EventSource<T> serves a parameter-typed publisher
//! rule: every user-authored body of such a method — an `override`, and an implementation of an interface method whose return is `owned` … included — meets both
//! cites: 28.14, 6.5
//! expect: run
//! stdout: 200
//! issue: 9275
module Conf;

import System.Threading;

public class Counter2
  private _n: int := 0;
  public method Hit()
    _n := _n + 1;
  end Hit;
  public method Count(): int => _n;
end Counter2;
public class Ticks: IEvent<double>
  private owned readonly _source: EventSource<double> := new();
  public method Subscribe(scoped handler: (double) -> ()): owned Subscription => _source.Subscribe(handler);
  public method Raise()
    _source.Raise(1.0);
  end Raise;
end Ticks;

public class Program
  private static method Watch(ev: IEvent<double>, t: Ticks): int
    var c := new Counter2();
    do
      using var s := ev.Subscribe(lambda(x) => c.Hit());
      t.Raise();
    end;
    t.Raise();
    return c.Count();
  end Watch;
  public static method Main()
    var total := 0;
    using var t := new Ticks();
    for var i in 0 ..< 200 do
      total := total + Program.Watch(t, t);
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
