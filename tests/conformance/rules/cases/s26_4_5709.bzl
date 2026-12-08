//! case: s26_4_5709
//! doc: spec
//! section: 26.4
//! title: a permuted block reads a member of a field whose type is the class's own reordered parameters
//! rule: each bare single-segment non-nullable identifier introduces a fresh block-level type parameter
//! cites: 26.4, 14.5
//! expect: run
//! output: 4
//!   4
//! notes: Harvested from the rev-extblock reviews of the #10243/#10242/#10233/#10211/#10435 stack
//!   (r45-c-extblock + ff1, ACCEPT-W-NOTES). (reviewer probe o5, with the class pair replaced by a
//!   record).
module Conf;
import System;
// trace: Holder<K,V> declares pn: PR<V,K>. For Holder<int,string> pn is PR<string,int>, so pn.b (declared V in PR, the second argument) is the int. Block 1 `Holder<V, K>` binds V := int (Holder's first argument), so F(): V is the int 4, and the second block, `Holder<A, B>` with A := int, calls it: 4.
record PR<K, V>(a: K, b: V);
class Holder<K, V>
  public pn: PR<V, K>;
  public constructor(x: PR<V, K>) pn := x; end;
end Holder;
extension Holder<V, K>
  public method F(): V => this.pn.b;
end;
extension Holder<A, B>
  public method G(): A => this.F();
end;
public class Program
  public static method Main(): int
    var p := new PR<string, int>("hello", 4);
    using var h := new Holder<int, string>(p);
    Console.WriteLine(h.F());
    Console.WriteLine(h.G());
    return 0;
  end Main;
end Program;
