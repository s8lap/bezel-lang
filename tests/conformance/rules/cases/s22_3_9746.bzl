//! case: s22_3_9746
//! doc: spec
//! section: 22.3
//! title: a ref argument naming a generic class's property copies in and writes back once per call
//! rule: on **normal return** the setter is called once with the slot's final value
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 202
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r14_generic_field). The property V is
//!   an accessor-mediated target (22.3), so each call reads it once, the callee appends "c" to the
//!   copy, and on normal return the setter stores the result once: 2 + 200 = 202. A missed write-back
//!   would leave the length at 2; a doubled one would not change this length but would change the
//!   count of setter calls the rule fixes at one.
module Conf;

public class Box<T>
  private f: T;

  public constructor(v: T)
    this.f := v;
  end constructor;

  public property V: T
    get => this.f;
    set => this.f := value;
  end V;
end Box;

public class Program
  public static method Bump(ref s: string, t: string)
    s := s + t;
  end Bump;

  public static method Main(): int
    using var b := new Box<string>("a" + "b");
    for var i in 0 ..< 200 do
      Bump(ref b.V, "c");
    end for;
    Console.WriteLine(b.V.Length);
    return 0;
  end Main;
end Program;
