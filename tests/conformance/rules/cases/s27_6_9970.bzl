//! case: s27_6_9970
//! doc: spec
//! section: 27.6
//! title: a generic method reference with two type arguments is formed at int and string and at string and
//!   int
//! rule: A method reference over a **generic method** — one declaring type parameters of its own — names
//!   its type arguments on the member name
//! cites: 27.6, 14.1, 28.9
//! expect: run
//! stdout: 20590
//! issue: 9721
//! notes: Harvested from the #9721 review (r43-rev-c186-9721, p4_multi_tparams). The first reference
//!   returns s: 690 in all. The second returns j: 0 + ... + 199 = 19900. 690 + 19900 = 20590.
module Conf;

public class Program
  public static method Snd<A, B>(a: A, b: B): B
    return b;
  end Snd;
  public static method Main()
    var t := 0;
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var f: (int, string) -> string := Program.Snd<int, string>;
      var r := f(j, s);
      t := t + r.Length;
      var f2: (string, int) -> int := Program.Snd<string, int>;
      t := t + f2(s, j);
    end;
    Console.WriteLine(t);
  end Main;
end Program;
