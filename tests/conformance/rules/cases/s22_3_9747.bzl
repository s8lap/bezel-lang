//! case: s22_3_9747
//! doc: spec
//! section: 22.3
//! title: a ref argument naming a property over an inherited field copies in and writes back once per call
//! rule: for `ref`, the getter is called once to produce the callee's slot value
//! cites: 22.3, 28.9
//! expect: run
//! stdout: 202
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r11_inherit). The property P of
//!   Derived reads and writes the protected field `f` it inherits from Base. Each call's copy-in is
//!   the getter's string, the callee appends "c", and the setter stores the result once on normal
//!   return: 2 + 200 = 202.
module Conf;

public class Base
  protected f: string;

  public constructor()
    this.f := "a" + "b";
  end constructor;
end Base;

public class Derived: Base
  public constructor()
    base();
  end constructor;

  public property P: string
    get => this.f;
    set => this.f := value;
  end P;
end Derived;

public class Program
  public static method Bump(ref s: string, t: string)
    s := s + t;
  end Bump;

  public static method Main(): int
    using var d := new Derived();
    for var i in 0 ..< 200 do
      Bump(ref d.P, "c");
    end for;
    Console.WriteLine(d.P.Length);
    return 0;
  end Main;
end Program;
