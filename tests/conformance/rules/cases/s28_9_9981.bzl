//! case: s28_9_9981
//! doc: spec
//! section: 28.9
//! title: an Object local assigned from the loop variable over an owned-array call result outlives the array
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 400
//! notes: Harvested from the #8695/#8696 review (r43-rev-m178-8695, probe b_many_read). An `Object` local
//!   assigned from a string is a copy of a runtime-managed reference (28.9), so it must keep the string
//!   alive after the owned array the call returned is disposed at the end of the loop. The program reads
//!   the local after that point; the last element is "s2" (length 2): 200 x 2 = 400.
module Conf;

public class Program
  public static method Many(n: int): owned Array<string>
    var a := new Array<string>();
    a.Add("s" + n.ToString());
    a.Add("s" + (n + 1).ToString());
    return a;
  end Many;

  public static method Read(x: string): int
    var o: Object := "";
    for var s in Program.Many(1) do
      o := s;
    end for;
    return o.ToString().Length;
  end Read;

  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var x := "s" + i.ToString();
      total := total + Program.Read(x);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
