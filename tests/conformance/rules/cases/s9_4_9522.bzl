//! case: s9_4_9522
//! doc: spec
//! section: 9.4
//! title: a method reference over a byte receiver is capture-free, so its
//!   scoped holder may be returned
//! rule: nothing where the type holds no borrows
//!   ([§3.6](#sec-derived-type-properties)), so such a closure is
//!   capture-free and goes wherever a capture-free function value goes
//! cites: 9.4, 26.7, 27.6, 28.3, 28.14
//! expect: run
//! stdout: 200
//! issue: 10474
//! notes: Harvested from the rev-m50-rb (n07) review (corpus-candidates).
module Conf;
// trace: byte is a primitive (value-shaped) receiver that holds no borrows: `this.L` captures it by copy
//   (27.6, 9.4), no source (28.3), capture-free. h.Run() = 1 per iteration, 200 iterations = 200.
public class H
  private scoped cb: () -> int;
  public constructor(scoped f: () -> int) this.cb := f; end constructor;
  public method Run(): int => cb();
end H;
extension byte
  public method L(): int => 1;
  public method Make(): owned H
    return new H(this.L);
  end Make;
end;
public static class Program
  public static method Main(): int
    var total := 0;
    for var j in 0..<200 do
      var r := byte(3);
      using var h := r.Make();
      total := total + h.Run();
    end;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
