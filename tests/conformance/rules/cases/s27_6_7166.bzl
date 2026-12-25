//! case: s27_6_7166
//! doc: spec
//! section: 27.6
//! title: a method reference formed in a generic body is refused when the target does not match
//! rule: A reference's formed type (§12.7 Function-typed targets) is the callee's own
//!   signature read as a function type
//!   ... The reference's signature must be compatible with the target function type: its
//!   parameter and return types unify with the target's under the standard
//!   implicit-conversion rules
//! cites: 27.6, 5.1, 14.1
//! expect: reject
//! diagnostic: has a type that is not implicitly convertible to the target type
//! issue: 3524
//! notes: Harvested from the #3524 review's corpus-candidates (ref_helper-cB1,
//!   refused shape). The reference is formed over a member of another generic
//!   type instantiated at the enclosing class's own type parameter, so the
//!   callee's signature is the constructed member's — `() -> T` at the
//!   instantiation — and a target of `() -> int` does not unify with it: a
//!   type parameter does not implicitly convert to a primitive (§5.1), so the
//!   formation is refused where it is written. The corpus's own rows at
//!   this rule are s27_6_9911, s27_6_9912 and s27_6_9916 (a reference over a
//!   built-in's static member) and s27_6_9913 (a reference bound to a
//!   value-typed slot); this row is the shape over a member of another
//!   GENERIC type, read at the enclosing class's own type parameter.
module Conf;
import System;

public class Cell<V>
  public v: V;
  public constructor(x: V)
    v := x;
  end constructor;
  public method Get(): V => v;
end Cell;

public class G<T>
  public method M(x: T): int
    var c := new Cell<T>(x);
    var f: () -> int := c.Get;
    return f();
  end M;
end G;

public class Program
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
