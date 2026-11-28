//! case: s27_6_9975
//! doc: spec
//! section: 27.6
//! title: a nullable-parameter generic method reference called with null returns null
//! rule: A method reference over a **generic method** — one declaring type parameters of its own — names
//!   its type arguments on the member name
//! cites: 27.6, 14.1, 28.9
//! expect: run
//! stdout: 890
//! issue: 9721
//! notes: Harvested from the #9721 review (r43-rev-c186-9721, r1_null_f). Null results count 200 and the
//!   lengths add 690, so 890. A control.
module Conf;

public class Program
  public static method Id<T>(p: T?): T?
    return p;
  end Id;
  public static method Main()
    var t := 0;
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var f: (string?) -> string? := Program.Id<string>;
      var a := f(null);
      if a = null then t := t + 1; end;
      t := t + s.Length;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
