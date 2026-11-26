//! case: s28_9_9985
//! doc: spec
//! section: 28.9
//! title: an Object local assigned from a bang-asserted nullable local keeps the string alive
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 400
//! notes: Harvested from the #8695/#8696 review (r43-rev-m178-8695, probe g_localnull_read). An `Object` local
//!   assigned from a string is a copy of a runtime-managed reference (28.9), so it must keep the string
//!   alive after the nullable local that produced it goes out of use. The program reads the local after
//!   that point; `StrN(1)` is "s1" (length 2): 200 x 2 = 400.
module Conf;

public class Program
  public static method StrN(n: int): string? => "s" + n.ToString();

  public static method Read(x: string): int
    var y: string? := Program.StrN(1);
    var o: Object := "";
    o := y!;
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
