//! case: s6_6_6401
//! doc: spec
//! section: 6.6
//! title: a compound assignment on an inherited property runs the base's getter and setter
//! rule: when the final segment is accessor-mediated (a property or an indexer),
//!   its getter and setter are each invoked exactly once — the getter produces
//!   the left operand, the setter stores the result
//! cites: 6.6, 23.3, 14.1
//! expect: run
//! output: gg 13
//! notes: Harvested from the rv-9203 review's corpus candidate
//!   genbase_comp.bzl, trimmed to the compound assignment it is about: the
//!   dictionary and the record R the program also used are dropped, and the
//!   class S keeps the inherited property Pq and the Show method that prints
//!   the base's storage. Pq is a block-form property of the generic base
//!   B1<T>, whose getter reads _b and whose setter stores into _b; the
//!   compound assignment invokes the getter once, adds 9 to the 4 it read, and
//!   invokes the setter once, so _b holds 13 and the printed line is gg 13.
module M;

public class B1<T>
  protected _g: T;
  protected _b: int := 4;

  public constructor(a: T)
    _g := a;
  end constructor;

  public property Pq: int
    get => _b;
    set => _b := value;
  end Pq;
end B1;

public class S: B1<string>
  public constructor()
    base("gg");
  end constructor;

  public method Mk()
    Pq += 9;
  end Mk;

  public method Show()
    Console.WriteLine(_g + " " + _b.ToString());
  end Show;
end S;

public class Program
  public static method Main()
    using var s := new S();
    s.Mk();
    s.Show();
  end Main;
end Program;
