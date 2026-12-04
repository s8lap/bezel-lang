//! case: s21_4_9929
//! doc: spec
//! section: 21.4
//! title: an Object annotation over Array<T> elements boxes value elements and keeps reference elements
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 8.6, 14.1
//! expect: run
//! output: 2
//!   1
//!   1
//!   1
//!   1
//!   1
//!   2
//!   s
//!   Cls7
//!   2
//! issue: 10017
//! notes: Harvested from the #10017 review (rev-c19, probe cc02_object_for_generic_array_t_all_kinds,
//!   cut to int, double, record, string and class elements; enum and double renderings are not
//!   asserted). In a generic body the element type is the type parameter T; each instantiation is
//!   admitted: a value T (int, double, a record) converts to Object by boxing and a reference T
//!   (string, a class) converts directly (5.1, 8.6). `Object?` over a non-nullable element is the
//!   nullable lift of the same conversion (the last two blocks).
module Conf;
// trace: Count<T> counts the elements of each array: ai holds 1, 2 (2); ad holds 1.5 (1); ap holds one
// trace: record (1); as_ holds "s" (1); ak holds c7 (1). Show<T>(ai) then Show<T>(as_) and Show<T>(ak) print 1
// trace: and 2 for ai, then s, then Cls7 (the class's ToString override). Opt<int> counts ai again: 2

public record Pt
  public x: int;
  public y: int;
  // #10232 (§9.1 / §9.2 / §22.7, v0.361): a body record's constructors are
  // the ones its body DECLARES — §22.7 hands a record's construction surface
  // to §9.1/§9.2, and neither gives a body-only record a constructor — so
  // `new Pt(1, 2)` needs a declared one. The case's subject (§21.4's Object
  // annotation over Array<T> elements) is untouched by the added member.
  public constructor(px: int, py: int)
    x := px;
    y := py;
  end constructor;
end Pt;

public class Cls
  public v: int;
  public constructor(v: int)
    this.v := v;
  end constructor;
  public override method ToString(): string => $"Cls{this.v}";
end Cls;

public class Program
  static method Count<T>(a: Array<T>): int
    var n := 0;
    for var x: Object in a do
      n := n + 1;
    end for;
    return n;
  end Count;

  static method Show<T>(a: Array<T>)
    for var x: Object in a do
      var t := x.ToString();
      Console.WriteLine(t);
    end for;
  end Show;

  static method Opt<T>(a: Array<T>): int
    var n := 0;
    for var x: Object? in a do
      n := n + 1;
    end for;
    return n;
  end Opt;

  public static method Main()
    var ai := new Array<int>();
    ai.Add(1);
    ai.Add(2);
    var ad := new Array<double>();
    ad.Add(1.5);
    var ap := new Array<Pt>();
    ap.Add(new Pt(1, 2));
    var as_ := new Array<string>();
    as_.Add("s");
    var ak := new Array<Cls>();
    using var c7 := new Cls(7);
    ak.Add(c7);
    Console.WriteLine(Count<int>(ai));
    Console.WriteLine(Count<double>(ad));
    Console.WriteLine(Count<Pt>(ap));
    Console.WriteLine(Count<string>(as_));
    Console.WriteLine(Count<Cls>(ak));
    Show<int>(ai);
    Show<string>(as_);
    Show<Cls>(ak);
    Console.WriteLine(Opt<int>(ai));
  end Main;
end Program;
