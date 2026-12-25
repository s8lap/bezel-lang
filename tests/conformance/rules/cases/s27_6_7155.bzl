//! case: s27_6_7155
//! doc: spec
//! section: 27.6
//! title: a method reference formed in a generic body takes the instantiation's signature
//! rule: A reference's formed type (§12.7 Function-typed targets) is the callee's own
//!   signature read as a function type
//! cites: 27.6, 14.1
//! expect: run
//! stdout: 70000000000
//! issue: 3524
//! notes: Harvested from the #3524 review's corpus-candidates (ref_recref-cB).
//!   The reference is formed over a member of another generic type
//!   instantiated at the enclosing class's own type parameter, so the
//!   callee's signature is the constructed member's — `() -> T` at the
//!   instantiation — and the value that flows through it is the long the
//!   constructor was given. Were the erased template's signature the one
//!   read, the target type `() -> T` would not match it and the program
//!   would not compile. The corpus's own search for this sentence ("A
//!   reference's formed type") found the rows s27_6_9911, s27_6_9912 and
//!   s27_6_9916, all of them a reference over a BUILT-IN's static member,
//!   and the refusal s27_6_9913, a reference bound to a value-typed slot;
//!   this row is the shape over a member of another GENERIC type, read at
//!   the enclosing class's own type parameter.
module Conf;
import System;

public record Bx<W>(Value: W)
  public method Get(): W => Value;
end Bx;

public class G<T>
  public v: T;
  public constructor(x: T)
    var b := new Bx<T>(x);
    var g: () -> T := b.Get;
    v := g();
  end constructor;
end G;

public class Program
  public static method Main(): int
    using var g := new G<long>(70000000000L);
    Console.WriteLine($"{g.v}");
    return 0;
  end Main;
end Program;
