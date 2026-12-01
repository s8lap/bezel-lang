//! case: s14_2_0915
//! doc: spec
//! section: 14.2
//! title: a class-level where-W-value parameter and an extension's own where clause forward to a value generic
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit
//! cites: 14.2, 26.4, 3.6
//! expect: run
//! output: q
//!   9
//!   4
//! notes: Harvested from the #9585 review (rev-m09m13, probe cand_s14_2_value_fwd_class_ext). Inside
//!   `class Box<W> where W: value` and inside `extension Array<W> where W: value` (26.4: the block's
//!   parameter has the block's own where clause) the argument `W` to `G.Id<T> where T: value` is a type
//!   parameter carrying that same constraint (14.2 case 1). Trace. `Box<P>.Get` returns the record: Name
//!   q. `a.First2()` over Array<int> [9] returns 9. The lambda `l(4)` calls `G.Id<int>`: 4.
module Conf;

public record P(Name: string, Age: int);

public class G
  public static method Id<T>(x: T): T where T: value => x;
end G;

public class Box<W> where W: value
  public method Get(x: W): W => G.Id<W>(x);
end Box;

extension Array<W> where W: value
  public method First2(): W => G.Id<W>(this[0]);
end extension;

public class Program
  public static method Main()
    var b := new Box<P>();
    Console.WriteLine(b.Get(new P("q", 3)).Name);
    var a := new Array<int>();
    a.Add(9);
    Console.WriteLine(a.First2());
    var l := lambda(x: int) => G.Id<int>(x);
    Console.WriteLine(l(4));
  end Main;
end Program;
