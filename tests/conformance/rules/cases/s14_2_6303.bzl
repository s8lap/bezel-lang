//! case: s14_2_6303
//! doc: spec
//! section: 14.2
//! title: two bounds give the generic body the event face's members
//! rule: Inside the generic body, T's surface includes IFoo's members, regardless of which conformance category T belongs to; the body cannot tell whether T was satisfied by a class, a record, an enum, an interface, a primitive, or another type parameter, and does not need to.
//! cites: 14.2
//! expect: run
//! stdout: got 7
//! notes: r49-11309-final corpus-candidates/ev_two_plain.bzl.
//!   The body carries two bounds, `IName` and `IEvent<int>`; the event face supplies `Subscribe`, so the call resolves and the handler runs; the first line is "got 7".

module Conf;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public interface IName
  method Name(): string;
end IName;
public class Src: IEvent<int>, IName
  private owned _s: EventSource<int>;
  public constructor()
    _s := new EventSource<int>();
  end constructor;
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription => _s.Subscribe(handler);
  public method Fire(): () => _s.Raise(7);
  public method Name(): string => "n";
end Src;
public class Program
  static method Sub<E>(e: E, src: Src): () where E: IName, IEvent<int>
    using var s := e.Subscribe(lambda(x) => Console.WriteLine($"got {x}"));
    src.Fire();
  end Sub;
  public static method Main(): int
    using var src := new Src();
    Sub(src, src);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
