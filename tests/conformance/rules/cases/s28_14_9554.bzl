//! case: s28_14_9554
//! doc: spec
//! section: 28.14
//! title: a returned scoped holder built from this.L in a class member is
//!   rejected
//! rule: A bounding object that is none of the admitted resolutions — a plain
//!   expression, a parameter, a returned value that reaches no admitted slot
//!   — admits no capture-bearing arguments (capture-free callbacks are always
//!   admitted).
//! cites: 28.14, 27.6, 28.3, 26.7
//! expect: reject
//! diagnostic: capture-bearing
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n22) review (corpus-candidates).
module Conf;
// trace: In a class member `this.L` binds a class receiver by reference (27.6), so the reference is
//   capture-bearing; the holder is returned from the member, a bounding object that is no admitted resolution
//   (28.14). Rejected at `new H(this.L)`.
public class H
  private scoped cb: () -> int;
  public constructor(scoped f: () -> int) this.cb := f; end constructor;
  public method Run(): int => cb();
end H;
public class D
  public v: int;
  public constructor(x: int) v := x; end constructor;
  public method L(): int => v;
  public method Make(): owned H
    return new H(this.L);
  end Make;
end D;
public static class Program
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      using var d := new D(3);
      using var h := d.Make();
      total := total + h.Run();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
