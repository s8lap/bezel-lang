//! case: s28_9_9980
//! doc: spec
//! section: 28.9
//! title: an Object local assigned from the loop variable over a fresh Split result outlives the array
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 690
//! notes: Harvested from the #8695/#8696 review (r43-rev-m178-8695, probe a_split_read). An `Object` local
//!   assigned from a string is a copy of a runtime-managed reference (28.9), so it must keep the string
//!   alive after the fresh `Split` array and the loop variable are gone. The program reads the local
//!   after that point; the length of `x` is 1 (letter s) plus the digits of i: 690 over i in 0..199 (20 +
//!   270 + 400).
module Conf;

public class Program
  public static method Read(x: string): int
    var o: Object := "";
    for var s in x.Split(',') do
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
