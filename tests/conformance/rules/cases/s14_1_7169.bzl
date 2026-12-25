//! case: s14_1_7169
//! doc: spec
//! section: 14.1
//! title: a generic type's own declaration names it without its type arguments
//! rule: The rule holds inside a generic type's own declaration — its member
//!   bodies, field initializers and member signatures: there, too, the bare `Box`
//!   fixes arity 0 (§2.2), and the current instantiation is spelled with the type's
//!   own parameters, `Box<T>` …
//! cites: 14.1, 2.2
//! expect: reject
//! diagnostic: generic-argument count does not match type's generic-parameter count
//! issue: 3524
//! notes: Written from §14.1's arity sentence, at the arity shape the
//!   #3524 fix's own reading rests on; the #3524 review's corpus-candidates
//!   carry no arity probe, so this row has no probe of its own. The rule
//!   holds inside the generic type's own declaration: the bare `Box` in a
//!   member signature fixes arity 0, and the current instantiation is
//!   spelled with the type's own parameter, `Box<T>` — which is what
//!   s14_1_7177, the accepting twin of this row, does. The corpus's own
//!   search for this sentence ("The rule holds inside a generic type's own
//!   declaration") found no row that used it, and its search for the arity
//!   rows of this section found no row for the spelling inside the
//!   declaring type.
module Conf;
import System;

public class Box<T>
  public v: T;
  public constructor(x: T)
    v := x;
  end constructor;
  public method M(b: Box): int => 0;
end Box;

public class Program
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
