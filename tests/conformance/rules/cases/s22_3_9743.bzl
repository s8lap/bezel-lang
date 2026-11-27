//! case: s22_3_9743
//! doc: spec
//! section: 22.3
//! title: a callee that clears and refills the array does not move a ref slot copied in from an element
//! rule: Accessor-mediated arguments are never aliases of each other or of anything else during the call.
//! cites: 22.3
//! expect: run
//! stdout: 202
//! notes: Harvested from the #9606 review (r43-rev-c148-9606, probe r08_clear). The slot `s` is a copy of
//!   l[0] taken at the call ("ab" at first), never an alias of it. The callee clears the array and
//!   adds "zw", then writes s := s + "q"; on normal return the setter stores that string at l[0],
//!   replacing "zw". Each call therefore appends one "q" to the previous string: 2 + 200 = 202. A
//!   true alias would read "zw" after the refill and print 3.
module Conf;

public class Program
  public static method Mut(ref s: string, l: Array<string>)
    l.Clear();
    l.Add("z" + "w");
    s := s + "q";
  end Mut;

  public static method Main(): int
    var l := new Array<string>();
    l.Add("a" + "b");
    for var i in 0 ..< 200 do
      Mut(ref l[0], l);
    end for;
    Console.WriteLine(l[0].Length);
    return 0;
  end Main;
end Program;
