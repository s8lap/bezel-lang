//! case: s14_2_6302
//! doc: spec
//! section: 14.2
//! title: the bound of a generic class's parameter gives the body its members
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to; the body cannot tell whether T was satisfied by a class, a record, an enum, an interface, a primitive, or another type parameter, and does not need to.
//! cites: 14.2, 14.1
//! expect: run
//! stdout: got 7
//! notes: r49-11309-final corpus-candidates/ev_gcls_plain.bzl.
//!   The generic class `Run<E>`'s own type parameter carries the bound `IEvent<int>`, so `e.Subscribe` resolves in the class body and the handler runs; the first line is "got 7".

module Conf;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public class Src: IEvent<int>
  private owned _s: EventSource<int>;
  public constructor()
    _s := new EventSource<int>();
  end constructor;
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription => _s.Subscribe(handler);
  public method Fire(): () => _s.Raise(7);
end Src;
public class Run<E> where E: IEvent<int>
  public constructor() end constructor;
  public method Sub(e: E, src: Src): ()
    using var s := e.Subscribe(lambda(x) => Console.WriteLine($"got {x}"));
    src.Fire();
  end Sub;
end Run;
public class Program
  public static method Main(): int
    using var src := new Src();
    using var r := new Run<Src>();
    r.Sub(src, src);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
