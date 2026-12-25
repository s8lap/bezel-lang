//! case: s23_3_6401
//! doc: spec
//! section: 23.3
//! title: an inherited block-form property's setter takes the property's declared type
//! rule: The parameter is `value` in every setter, and its type is always the
//!   property's declared type, so neither is written.
//! cites: 23.3, 14.1
//! expect: run
//! output: gg 9
//! issue: 9203
//! notes: Harvested from the rv-9203 review's corpus candidate genbase_setter.bzl,
//!   trimmed to the generic base and the class that derives from it: the
//!   dictionary and the record R the program also used are dropped. The base
//!   declares the block-form property Pq: int, whose setter stores its value
//!   parameter into _b, and the derived class S: B1<string> assigns to the
//!   inherited property by its bare name. The setter's parameter is `value` and
//!   its type is the property's declared type — int — so the assignment stores
//!   the 9 into the base's _b; the base's other field _g keeps the "gg" the
//!   constructor was given, so the printed line is gg 9.
module Conf;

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
    Pq := 9;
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
