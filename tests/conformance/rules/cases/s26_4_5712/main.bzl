//! case: s26_4_5712
//! doc: spec
//! section: 26.4
//! title: permuted and two-block extension blocks in an importing module bind as in one module
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 26.5, 2.8
//! expect: run
//! output: world/world/4
//!   rec/7
//!   hello
//!   hello
//!   5
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probes xmod_L and xmod_A).
module A;
import System;
import L;
// trace: the library L declares Pair, PR and Box; the importer declares the blocks. Pair<int,string>(4,"world") under `Pair<V, K>` (V := int, K := string): HB renders b, Bv and a: "world/world/4". PR<int,string>(7,"rec") under `PR<V, K>`: RH renders b/a: "rec/7". Box<string>("hello") through blocks `Box<T>` and `Box<U>`: G() and GP() are "hello"; Box<int>(5).G() is 5. An external instantiation behaves as a same-module one.
extension Pair<V, K>
  public method HB(): string => $"{this.b}/{this.Bv}/{this.a}";
end;
extension PR<V, K>
  public method RH(): string => $"{this.b}/{this.a}";
end;
extension Box<T>
  public method F(): T => this.v;
  public method FP(): T => this.Pv;
end;
extension Box<U>
  public method G(): U => this.F();
  public method GP(): U => this.FP();
end;
public class Program
  public static method Main(): int
    using var q := new Pair<int, string>(4, "world");
    Console.WriteLine(q.HB());
    var r := new PR<int, string>(7, "rec");
    Console.WriteLine(r.RH());
    using var b := new Box<string>("hello");
    Console.WriteLine(b.G());
    Console.WriteLine(b.GP());
    using var c := new Box<int>(5);
    Console.WriteLine(c.G());
    return 0;
  end Main;
end Program;
