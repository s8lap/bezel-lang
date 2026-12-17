//! case: s28_11_2163
//! doc: spec
//! section: 28.11
//! title: control: a class instance stored through the same lambda faults in checked mode
//! rule: with K4.1's backstop as the named safety net for a class-instance element — a
//!   runtime-managed element is held by its slot … and is outside the residual
//! cites: 28.2, 28.3, 28.9
//! expect: run
//! stdout: faulted
//! flags: --checked-disposal
//! issue: 9219
//! notes: The class twin of s28_9_2161 (proposal 0216 §8): the class half of §28.11's residual is
//!   unchanged by v0.362. Flips to reject at proposal 0212's stage 3: the lambda keeps its plain
//!   parameter, which §28.15's callee-side rule then rejects whatever the argument (0212 §8.15).
module Conf;

public interface IHx
  readonly property P: (IHx) -> int;
end IHx;

public class Cx: IHx
  private _n: int;
  public property P: (IHx) -> int => lambda(x: IHx) => 1;
  public constructor(n: int)
    _n := n;
  end constructor;
  destructor
  end destructor;
end Cx;

public class Program
  public static method Main(): int
    var t := 0;
    var a := new Array<IHx>();
    for var i in 0 ..< 200 do
      using var c := new Cx(i);
      var f: (IHx) -> int := lambda(x: IHx) => do a.Add(x); return 1; end;
      t := t + f(c);
    end for;
    try
      Console.WriteLine(a[0].P(a[0]));
    catch
      var ex: DisposedAccessException => Console.WriteLine("faulted");
    end try;
    return 0;
  end Main;
end Program;
