//! case: s26_4_5708
//! doc: spec
//! section: 26.4
//! title: a chain of three permuted blocks reads each call's result at the receiver's positional binding
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 14.5, 26.5
//! expect: run
//! output: hello
//!   hello
//!   hello
//!   99999999999
//!   99999999999
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe o4).
module Conf;
import System;
// trace: Pair<int,string>(4,"hello"). Block 1 `Pair<V, K>` binds V := int, K := string: F(): K reads this.b (string) and FP(): K the property Bv (declared V in Pair, string). Block 2 `Pair<A, B>` binds A := int, B := string: G(): B calls F, GP(): B calls FP. Block 3 `Pair<X, Y>`: H(): Y calls G, HP(): Y calls GP, HH() interpolates G(). All print "hello". Pair<string,long>("s", 99999999999L): V := string, K := long, so F() reads b as long: H() and HP() print 99999999999.
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
  public property Bv: V => this.b;
end Pair;
extension Pair<V, K>
  public method F(): K => this.b;
  public method FP(): K => this.Bv;
end;
extension Pair<A, B>
  public method G(): B => this.F();
  public method GP(): B => this.FP();
end;
extension Pair<X, Y>
  public method H(): Y => this.G();
  public method HP(): Y => this.GP();
  public method HH(): string => $"{this.G()}";
end;
public class Program
  public static method Main(): int
    using var p := new Pair<int, string>(4, "hello");
    Console.WriteLine(p.H());
    Console.WriteLine(p.HP());
    Console.WriteLine(p.HH());
    using var q := new Pair<string, long>("s", 99999999999L);
    Console.WriteLine(q.H());
    Console.WriteLine(q.HP());
    return 0;
  end Main;
end Program;
