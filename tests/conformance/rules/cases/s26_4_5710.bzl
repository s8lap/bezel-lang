//! case: s26_4_5710
//! doc: spec
//! section: 26.4
//! title: a block head that binds a parameter at nested depth reads a method result at that instantiation
//! rule: `extension Dictionary<K, Array<V>>` binds `K` and `V`
//! cites: 26.4, 26.5
//! expect: run
//! output: hello
//!   hello
//!   99999999999
//!   99999999999
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe o9, with the nested class replaced by a
//!   record).
module Conf;
import System;
// trace: `extension Pair<A, Bx<B>>` binds A and B through the nested argument: for Pair<int, Bx<string>> A := int, B := string; for Pair<string, Bx<long>> A := string, B := long. FV() (block 1, V := Bx<string>) returns the Bx; G(): Bx<B> returns it, H(): B reads its v. The string receiver prints "hello" twice, the long receiver 99999999999 twice.
record Bx<T>(v: T);
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
  public property Bv: V => this.b;
end Pair;
extension Pair<K, V>
  public method FV(): V => this.b;
end;
extension Pair<A, Bx<B>>
  public method G(): Bx<B> => this.FV();
  public method H(): B => this.FV().v;
end;
public class Program
  public static method Main(): int
    var i := new Bx<string>("hello");
    using var p := new Pair<int, Bx<string>>(4, i);
    Console.WriteLine(p.G().v);
    Console.WriteLine(p.H());
    var j := new Bx<long>(99999999999L);
    using var q := new Pair<string, Bx<long>>("s", j);
    Console.WriteLine(q.G().v);
    Console.WriteLine(q.H());
    return 0;
  end Main;
end Program;
