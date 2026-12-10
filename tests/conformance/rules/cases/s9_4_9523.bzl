//! case: s9_4_9523
//! doc: spec
//! section: 9.4
//! title: an int extension may return a method reference bound to its
//!   receiver; the copy is taken at formation
//! rule: nothing where the type holds no borrows
//!   ([§3.6](#sec-derived-type-properties)), so such a closure is
//!   capture-free and goes wherever a capture-free function value goes
//! cites: 9.4, 26.7, 27.6, 28.3
//! expect: run
//! stdout: 2000
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n20) review (corpus-candidates).
module Conf;
// trace: r = 5; r.Get() returns this.Twice formed at r = 5, captured by copy (27.6, 9.4), capture-free so it
//   may be returned (9.4). Then r := 100 does not change the copy: f() = 5 * 2 = 10. 200 iterations = 2000.
public class H
  private scoped cb: () -> int;
  public constructor(scoped f: () -> int) this.cb := f; end constructor;
  public method Run(): int => cb();
end H;
extension int
  public method Twice(): int => this * 2;
  public method Get(): () -> int => this.Twice;
end;
public static class Program
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      var r := 5;
      var f := r.Get();
      r := 100;
      total := total + f();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
