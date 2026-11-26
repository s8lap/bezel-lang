//! case: s28_9_9983
//! doc: spec
//! section: 28.9
//! title: an Object local assigned from a narrowed string-array element keeps it alive
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 690
//! notes: Harvested from the #8695/#8696 review (r43-rev-m178-8695, probe d_nullelem_read). An `Object` local
//!   assigned from a string is a copy of a runtime-managed reference (28.9), so it must keep the string
//!   alive after the loop over a nullable-element array ends. The program reads the local after that
//!   point; the array holds `x` itself, so the length is again 1 plus the digits of i: 690.
module Conf;

public class Program
  public static method Read(x: string): int
    using var arr := new Array<string?>();
    arr.Add(x);
    var o: Object := "";
    for var s in arr do
      if s <> null then
        o := s;
      end if;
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
