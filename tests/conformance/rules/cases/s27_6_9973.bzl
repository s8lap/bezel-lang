//! case: s27_6_9973
//! doc: spec
//! section: 27.6
//! title: a generic method calling a generic method with its own type parameter returns the argument
//! rule: are read at the formation exactly as at a call with that list
//! cites: 27.6, 14.1, 28.3
//! expect: run
//! stdout: 690
//! issue: 9721
//! notes: Harvested from the #9721 review (r43-rev-c186-9721, t3_nest_direct). Each s is "v" followed by
//!   j, so its length is 2, 3 or 4 characters for j in 0..9, 10..99, 100..199: 20 + 270 + 400 = 690
//!   over 200 iterations. A direct call, not a reference: a control that the call form was correct
//!   before and after the fix.
module Conf;

public class Program
  public static method Id<T>(p: T): T
    return p;
  end Id;
  public static method Nest<T>(p: T): T
    return Program.Id<T>(Program.Id<T>(p));
  end Nest;
  public static method Main()
    var t := 0;
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var r := Program.Nest<string>(s);
      t := t + r.Length;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
