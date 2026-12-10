//! case: s9_4_9524
//! doc: spec
//! section: 9.4
//! title: an int-receiver method-reference holder keeps the receiver value
//!   when the local is reassigned
//! rule: nothing where the type holds no borrows
//!   ([§3.6](#sec-derived-type-properties)), so such a closure is
//!   capture-free and goes wherever a capture-free function value goes
//! cites: 9.4, 26.7, 27.6, 28.3, 28.14
//! expect: run
//! stdout: 2800
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n24) review (corpus-candidates).
module Conf;
// trace: r = 7; r.Make() builds H over this.Twice, `this` captured by copy at formation = 7 (27.6, 9.4). r :=
//   1000 afterwards is not seen by the copy: h.Run() = 7 * 2 = 14. 200 iterations = 2800.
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
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      var r := 7;
      using var h := r.Make();
      r := 1000;
      total := total + h.Run();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
