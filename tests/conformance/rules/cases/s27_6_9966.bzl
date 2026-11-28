//! case: s27_6_9966
//! doc: spec
//! section: 27.6
//! title: a static generic method reference formed at string and called returns its argument
//! rule: A method reference over a **generic method** — one declaring type parameters of its own — names
//!   its type arguments on the member name
//! cites: 27.6, 14.1, 28.9
//! expect: run
//! stdout: 690
//! issue: 9721
//! notes: Harvested from the #9721 review (r43-rev-c186-9721, s4_single_generic). Each s is "v" followed
//!   by j, so its length is 2, 3 or 4 characters for j in 0..9, 10..99, 100..199: 20 + 270 + 400 =
//!   690 over 200 iterations. On the base the reference's closure releases the returned string once
//!   too often and the program aborts.
module Conf;

public class Program
  public static method Id<T>(p: T): T
    return p;
  end Id;
  public static method Main()
    var t := 0;
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var f: (string) -> string := Program.Id<string>;
      var r := f(s);
      t := t + r.Length;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
