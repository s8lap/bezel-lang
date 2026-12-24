//! case: s14_2_6305
//! doc: spec
//! section: 14.2
//! title: a generic class without the bound refuses the ordered call in its body
//! rule: the constraint is decided at that site, by `P`'s own constraints. `P` satisfies the constraint exactly when its constraints guarantee it at every substitution they admit, as a matter of language rule
//! cites: 14.2, 22.6
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! notes: Derived from the #10019 fix commit's refused shape: the generic
//!   class `Box<T>` declares no `where T: IComparable<T>`, so the
//!   constraint `Math.Min` reads is decided at the call by `T`'s own
//!   constraints, which establish nothing.

module Conf;
public class Box<T>
  private _a: T;
  public constructor(a: T) _a := a; end constructor;
  public method Lo(o: T): T => Math.Min(this._a, o);
end Box;
public class Program
  public static method Main(): int
    using var b := new Box<string>("a");
    Console.WriteLine(b.Lo("b"));
    return 0;
  end Main;
end Program;
