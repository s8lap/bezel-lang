//! case: s28_14_9553
//! doc: spec
//! section: 28.14
//! title: a returned scoped holder over a local class method reference is
//!   rejected in an extension over int
//! rule: A bounding object that is none of the admitted resolutions — a plain
//!   expression, a parameter, a returned value that reaches no admitted slot
//!   — admits no capture-bearing arguments (capture-free callbacks are always
//!   admitted).
//! cites: 28.14, 27.6, 28.3, 26.7
//! expect: reject
//! diagnostic: capture-bearing
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n21) review (corpus-candidates).
module Conf;
// trace: `c` is a local class instance and `c.Get` is a bound method reference captured by reference (27.6),
//   so it is capture-bearing and its source is the local `c`; the holder is returned, so its bounding object
//   is no admitted resolution (28.14). Rejected at `new H(c.Get)` although the receiver `this` is an int.
public class H
  private scoped cb: () -> int;
  public constructor(scoped f: () -> int) this.cb := f; end constructor;
  public method Run(): int => cb();
end H;
public interface IGet
  method Get(): int;
end IGet;
public class C: IGet
  public v: int;
  public constructor(x: int) v := x; end constructor;
  public method Get(): int => v;
end C;
extension int
  public method Twice(): int => this * 2;
  public method Make(): owned H
    var c := new C(this);
    return new H(c.Get);
  end Make;
end;
public static class Program
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      var r := 5;
      using var h := r.Make();
      total := total + h.Run();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
