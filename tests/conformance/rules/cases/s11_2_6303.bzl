//! case: s11_2_6303
//! doc: spec
//! section: 11.2
//! title: an implementation that spells the owned marker of a concrete slot is admitted
//! rule: The "must match exactly" rule above applies to every position where `owned` may appear, compared — like the parameter and return types — under the interface's substitution
//! cites: 11.2, 6.5
//! expect: run
//! stdout: ok
//! notes: r49-m77-10790 probes/corpus-candidates/10942_admit_ievent_owned.bzl.
//!   The built-in event face declares `owned Subscription` (stdlib §6.5)
//!   and the implementation spells the same marker on the concretely
//!   typed slot, so the two agree; the first line is "ok".

module Conf;
import System;
import System.Collections.Generic;
import System.Threading;
import System.Threading.Tasks;
public class T1: IEvent<double>
  private owned readonly _s: EventSource<double> := new();
  public method Subscribe(scoped handler: (double) -> ()): owned Subscription
    return _s.Subscribe(handler);
  end Subscribe;
end T1;
public class Program
  public static method Main(): int
    using var t := new T1();
    var e: IEvent<double> := t;
    using var s := e.Subscribe(lambda(x: double) => Console.WriteLine(x));
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
