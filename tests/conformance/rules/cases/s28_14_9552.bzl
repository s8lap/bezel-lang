//! case: s28_14_9552
//! doc: spec
//! section: 28.14
//! title: a scoped holder built from a method reference over a Random
//!   receiver is not returnable
//! rule: A bounding object that is none of the admitted resolutions — a plain
//!   expression, a parameter, a returned value that reaches no admitted slot
//!   — admits no capture-bearing arguments (capture-free callbacks are always
//!   admitted).
//! cites: 28.14, 27.6, 28.3, 26.7
//! expect: reject
//! diagnostic: capture-bearing
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n02) review (corpus-candidates).
module Conf;
// trace: Random is a class: `this` in an extension over it is captured by reference (27.6), so `this.L` is
//   capture-bearing; the constructed holder is returned and is no admitted bounding object (28.14). Rejected
//   at `new H(this.L)`.
public class H
  private scoped cb: () -> int;
  public constructor(scoped f: () -> int) this.cb := f; end constructor;
  public method Run(): int => cb();
end H;
extension Random
  public method L(): int => 1;
  public method Make(): owned H
    return new H(this.L);
  end Make;
end;
public static class Program
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      var r := new Random(1);
      using var h := r.Make();
      total := total + h.Run();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
