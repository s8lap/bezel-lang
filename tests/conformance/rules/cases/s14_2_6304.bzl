//! case: s14_2_6304
//! doc: spec
//! section: 14.2
//! title: a class conforms to an interface through a member its base declares
//! rule: Implementation may be direct (the class declares the matching members), inherited (a base class declares them), or compiler-generated (the implicit `Dispose`).
//! cites: 14.2, 14.1, 11.2
//! expect: run
//! stdout: 6264400
//! notes: r49-10019-rebase corpus-candidates/a06_iface_two_inst.bzl.
//!   `Bb` lists `IComparable<X>` and `IComparable<D>` and declares
//!   `CompareTo(other: D)`; `D` derives from `Bb` and declares no member of
//!   its own, so `D` conforms to `IComparable<D>` by the inherited
//!   implementation and `Math.Min` orders the two `D` operands by it. The
//!   first line is "6264400".

module P;
public class X
  public Z: int;
  public constructor() this.Z := 0; end constructor;
end X;
public class Bb: X, IComparable<X>, IComparable<D>
  public N: int; public S: string;
  public constructor(n: int) base(); this.N := n; this.S := "s" + n.ToString(); end constructor;
  public method CompareTo(other: X): int => 0;
  public method CompareTo(other: D): int => this.N - other.N;
end Bb;
public class D: Bb
  public constructor(n: int) base(n); end constructor;
end D;
public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0..<200 do
      using var x := new D(3); using var y := new D(1); using var z := new D(2);
      var s := new SortedSet<D>(); s.Add(x); s.Add(y); s.Add(z); var k := 1; for var e in s do total := total + k * e.N; k := k * 10; end for;
      var a := new Array<D>(); a.Add(x); a.Add(y); a.Add(z); total := total + a.Min().N * 1000 + a.Max().N * 10000 + Math.Min(x, y).N;
    end for;
    Console.WriteLine(total.ToString());
    return 0;
  end Main;
end Program;
