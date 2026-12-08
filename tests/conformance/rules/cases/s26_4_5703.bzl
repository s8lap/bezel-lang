//! case: s26_4_5703
//! doc: spec
//! section: 26.4
//! title: a permuted block head binds positionally, and a method of another block called from it agrees
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 14.5, 26.5
//! expect: run
//! output: hello
//!   hello
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe a11).
module Conf;
import System;
// trace: the head `Pair<V, K>` binds its first name to Pair's first argument and its second to the second, whatever the names: for Pair<int,string>(4,"hello") V := int, K := string. F(): K reads this.b, declared V in Pair, which is string, so "hello". The second block binds A := int, B := string; Second(): B calls this.F(), string, "hello".
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<V, K>
  public method F(): K => this.b;
end;
extension Pair<A, B>
  public method Second(): B => this.F();
end;
public class Program
  public static method Main(): int
    using var p := new Pair<int, string>(4, "hello");
    Console.WriteLine(p.F());
    Console.WriteLine(p.Second());
    return 0;
  end Main;
end Program;
