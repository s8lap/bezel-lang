//! case: s9_4_6010
//! doc: spec
//! section: 9.4
//! title: a constrained generic method calling a by-value generic record's member reads the live payload
//! rule: `this` binds a borrow of the receiver value
//! cites: 28.9, 28.3
//! expect: run
//! stdout: 41870
//! notes: Harvested from the #10515 review (rev-m179, probe q17_generic_record; unvetted file rewritten). The
//!   interface-dispatch spelling at a generic instantiation of a record; the caller's own payload fields are
//!   read afterwards.
module Conf;
// trace: Per i with L = len("p{i}") = len("x{i}"): ViaConstraint = L + i, Direct = L + i, p.X.Length = L: 3L + 2i. Sum
// L = 690, sum i = 19900: 3 * 690 + 2 * 19900 = 2070 + 39800 = 41870.

public interface ILen
  method Len(): int;
end ILen;

public record Pair<U>(N: int, S: string, X: U): ILen
  public method Len(): int
    return this.S.Length + this.N;
  end Len;
end Pair;

public class Program
  public static method ViaConstraint<T>(e: T): int where T: ILen
    return e.Len();
  end ViaConstraint;

  public static method Direct(e: Pair<string>): int
    return e.Len();
  end Direct;

  public static method Main()
    var total := 0;
    for var i in 0..<200 do
      var p := new Pair<string>(i, $"p{i}", $"x{i}");
      total := total + ViaConstraint<Pair<string>>(p) + Direct(p);
      total := total + p.X.Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
