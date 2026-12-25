//! case: s14_1_7168
//! doc: spec
//! section: 14.1
//! title: a generic type named without its type arguments is refused
//! rule: Bezel has no raw and no open generic type reference: `Box` bare and
//!   `Box<int, string>` are equally compile errors at a `class Box<T>`, each naming
//!   the declared arity
//! cites: 14.1, 2.2
//! expect: reject
//! diagnostic: generic-argument count does not match type's generic-parameter count
//! issue: 3524
//! notes: Written from §14.1's arity sentence, at the arity shape the
//!   #3524 fix's own reading rests on; the #3524 review's corpus-candidates
//!   carry no arity probe, so this row has no probe of its own. The rule
//!   names two spellings at a `class Box<T>` and this row is the other one:
//!   the bare `Box` supplies no type argument where the class declares one,
//!   so the reference is a compile error naming the declared arity. The
//!   accepting twin is s14_1_7176, the same class named with its one type
//!   argument. The corpus's own search for this sentence ("Bezel has no raw
//!   and no open generic type reference") found the row s14_1_7163, which is
//!   the sentence's other arm (`Box<int, string>`); the corpus's search for
//!   the arity rows of this section (s14_1_0002, the generic type named in
//!   receiver position) found no row for a bare generic type name.
module Conf;
import System;

public class Box<T>
  public v: T;
  public constructor(x: T)
    v := x;
  end constructor;
end Box;

public class Program
  public static method M(b: Box): int => 0;
  public static method Main(): int
    Console.WriteLine(1);
    return 0;
  end Main;
end Program;
