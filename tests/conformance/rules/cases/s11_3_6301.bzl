//! case: s11_3_6301
//! doc: spec
//! section: 11.3
//! title: a member an interface inherits from an interface it extends is reached through it
//! rule: for it an interface's members are those it declares and those it inherits (§11.2), an inherited member read at the arguments the extending interface's base clause gives it
//! cites: 11.2, 11.3
//! expect: run
//! stdout: got 7
//! notes: r49-11309-final corpus-candidates/ev_ext2_plain.bzl.
//!   `IMy` extends `IA`, which extends `IEvent<int>`, so `IMy`'s members are those it declares and those it inherits, and `Subscribe` is reached through `IMy`; the first line is "got 7".

module Conf;
import System;
import System.Collections.Generic;
import System.Threading.Tasks;
public interface IA: IEvent<int>
end IA;
public interface IMy: IA
end IMy;
public class Src: IMy
  private owned _s: EventSource<int>;
  public constructor()
    _s := new EventSource<int>();
  end constructor;
  public method Subscribe(scoped handler: (int) -> ()): owned Subscription => _s.Subscribe(handler);
  public method Fire(): () => _s.Raise(7);
end Src;
public class Program
  static method Sub(e: IMy, src: Src): ()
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
