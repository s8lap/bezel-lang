//! case: s9_4_9525
//! doc: spec
//! section: 9.4
//! title: an int-receiver method-reference holder may outlive the local that
//!   held the receiver
//! rule: nothing where the type holds no borrows
//!   ([§3.6](#sec-derived-type-properties)), so such a closure is
//!   capture-free and goes wherever a capture-free function value goes
//! cites: 9.4, 26.7, 27.6, 28.3
//! expect: run
//! stdout: 40200
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n25) review (corpus-candidates).
module Conf;
// trace: Mk(j) returns t.Make() with t = j + 1; the holder captured t by copy (no source, capture-free), so
//   returning it past t is admitted (9.4). h.Run() = Twice(j + 1) = 2 * (j + 1); the sum over j = 0..199 is 2
//   * 20100 = 40200.
public class H
  private scoped cb: () -> int;
  public constructor(scoped f: () -> int) this.cb := f; end constructor;
  public method Run(): int => cb();
end H;
extension int
  public method Twice(): int => this * 2;
  public method Make(): owned H
    return new H(this.Twice);
  end Make;
end;
public static class Program
  public static method Mk(a: int): owned H
    var t := a + 1;
    return t.Make();
  end Mk;
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      using var h := Mk(j);
      var junk := j * 31;
      total := total + h.Run();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
