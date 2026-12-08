//! case: s26_4_5702
//! doc: spec
//! section: 26.4
//! title: an extension method calling another two-parameter block's method reads this at the receiver's
//!   types
//! rule: bound by the receiver at a call or a property read
//! cites: 26.4, 26.5
//! expect: run
//! output: hello
//!   hello
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe v3).
module Conf;
import System;
// trace: Pair<int,string>(4,"hello"): block 1 binds K := int, V := string, F(): V reads b, "hello". Block 2 binds A := int, B := string; Second(): B calls this.F(), "hello".
class Pair<K, V>
  public a: K;
  public b: V;
  public constructor(x: K, y: V) a := x; b := y; end;
end Pair;
extension Pair<K, V>
  public method F(): V => this.b;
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
