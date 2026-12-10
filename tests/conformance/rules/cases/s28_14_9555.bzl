//! case: s28_14_9555
//! doc: spec
//! section: 28.14
//! title: a returned scoped holder built from this.L in an extension over a
//!   class is rejected
//! rule: A bounding object that is none of the admitted resolutions — a plain
//!   expression, a parameter, a returned value that reaches no admitted slot
//!   — admits no capture-bearing arguments (capture-free callbacks are always
//!   admitted).
//! cites: 28.14, 27.6, 28.3, 26.7
//! expect: reject
//! diagnostic: capture-bearing
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n23) review (corpus-candidates).
module Conf;
// trace: `extension C` over a class C: `this` is the class receiver, captured by reference (27.6),
//   capture-bearing; the returned holder is no admitted bounding object (28.14). Rejected at `new H(this.L)`.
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
extension C
  public method L(): int => this.v;
  public method Make(): owned H
    return new H(this.L);
  end Make;
end;
public static class Program
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      using var d := new C(3);
      using var h := d.Make();
      total := total + h.Run();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
