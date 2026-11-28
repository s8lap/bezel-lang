//! case: s27_6_9968
//! doc: spec
//! section: 27.6
//! title: an instance generic method reference with a nullable parameter and result returns its argument
//! rule: A method reference over a **generic method** — one declaring type parameters of its own — names
//!   its type arguments on the member name
//! cites: 27.6, 14.1, 28.9
//! expect: run
//! stdout: 690
//! issue: 9721
//! notes: Harvested from the #9721 review (r43-rev-c186-9721, q2_inst_IdQ). Each s is "v" followed by j,
//!   so its length is 2, 3 or 4 characters for j in 0..9, 10..99, 100..199: 20 + 270 + 400 = 690 over
//!   200 iterations. The argument is non-null, so every iteration counts.
module Conf;

public class H
  public constructor() end constructor;
  public method Id<T>(p: T): T
    return p;
  end Id;
  public method IdQ<T>(p: T?): T?
    return p;
  end IdQ;
end H;

public class Program
  public static method Main()
    var h := new H();
    var t := 0;
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var g: (string?) -> string? := h.IdQ<string>;
      var r2 := g(s);
      if r2 <> null then t := t + r2.Length; end;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
