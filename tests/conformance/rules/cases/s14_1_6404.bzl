//! case: s14_1_6404
//! doc: spec
//! section: 14.1
//! title: an inherited generic base's property is the base's member at the substituted type
//! rule: An instantiation of a generic declaration is the constructed type or constructed
//!   member obtained by substituting type arguments for its type parameters …
//! cites: 14.1, 23.3
//! expect: run
//! output: new 4
//! issue: 9203
//! notes: Harvested from the rv-9203 review's corpus candidate genbase_strset.bzl,
//!   trimmed to the generic base and the class that derives from it: the
//!   dictionary and the record R the program also used are dropped. The base
//!   declares the property Pq: T with a setter that stores into _g, and the
//!   derived class is S: B1<string>, so the inherited property is the base's
//!   constructed member at the type argument string — the setter's value
//!   parameter is a string — and the assignment stores "new" into the base's
//!   _g. The base's other field _b keeps its initial 4, so the printed line is
//!   new 4.
module Conf;

public class B1<T>
  protected _g: T;
  protected _b: int := 4;

  public constructor(a: T)
    _g := a;
  end constructor;

  public property Pq: T
    get => _g;
    set => _g := value;
  end Pq;
end B1;

public class S: B1<string>
  public constructor()
    base("gg");
  end constructor;

  public method Mk()
    Pq := "new";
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
