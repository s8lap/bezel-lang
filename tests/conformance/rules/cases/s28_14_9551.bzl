//! case: s28_14_9551
//! doc: spec
//! section: 28.14
//! title: a scoped holder built from a method reference over a StringBuilder
//!   receiver is not returnable
//! rule: A bounding object that is none of the admitted resolutions — a plain
//!   expression, a parameter, a returned value that reaches no admitted slot
//!   — admits no capture-bearing arguments (capture-free callbacks are always
//!   admitted).
//! cites: 28.14, 27.6, 28.3, 26.7
//! expect: reject
//! diagnostic: capture-bearing
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n01) review (corpus-candidates).
module Conf;
// trace: StringBuilder is a class: `this` in an extension over it is a borrowed class reference and `this.L`
//   captures it by reference (27.6), so the closure is capture-bearing. The returned holder is built at
//   `return new H(this.L)`: its bounding object is the constructed object, which is no `using var` local and
//   not `this` bound by form 3/4, so no capture-bearing argument is admitted (28.14). Rejected at `new
//   H(this.L)`.
public class H
  private scoped cb: () -> int;
  public constructor(scoped f: () -> int) this.cb := f; end constructor;
  public method Run(): int => cb();
end H;
extension StringBuilder
  public method L(): int => this.Length;
  public method Make(): owned H
    return new H(this.L);
  end Make;
end;
public static class Program
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      var r := new StringBuilder();
      using var h := r.Make();
      total := total + h.Run();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
