//! case: s28_3_10_5302
//! doc: spec
//! section: 28.3.10
//! title: the same literal with a non-throwing getter builds the OwningArray and returns its count
//! rule: Owned locals and owned parameters that are live when an exception
//!   propagates out of their enclosing block are disposed implicitly during
//!   stack unwinding
//! cites: 8.6
//! expect: run
//! output: 600
//! issue: 9653
//! notes: Admitting twin of the throwing-getter case: Take2 returns 1 + Count (2) =
//!   3 per iteration, 600 over 200 iterations.
module M; import System;
public interface IThing
  method N(): int;
end IThing;
public class C: IThing
  public v: int;
  public constructor(v: int) this.v := v; end constructor;
  public method N(): int => v;
end C;
public record R(V: int): IThing
  public method N(): int => V;
end R;
public class Q
  public k: int := 0;
  public property Bad: R
    get => do if this.k > 0 then throw new InvalidOperationException("g"); end if; return new R(2); end;
  end Bad;
  public static method Take2(owned xs: OwningArray<IThing>, t: int): int using var ys := move xs; return t + ys.Count; end Take2;
  public method Run(): int
    var c := new C(5); var r := Take2([c, Bad], 1); return r;
  end Run;
end Q;
public class Program
  public static method H(): int
    var q := new Q(); return q.Run();
  end H;
  public static method Main(): int
    var i := 0; var acc := 0;
    while i < 200 do
      try acc := acc + H(); catch InvalidOperationException => acc := acc + 1; end try;
      i := i + 1;
    end while;
    Console.WriteLine(acc); return 0;
  end Main;
end Program;
