//! case: s28_9_9987
//! doc: spec
//! section: 28.9
//! title: an Object local reassigned in nested loops over an array and a fresh Split result stays valid
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 690
//! notes: Harvested from the #8695/#8696 review (r43-rev-m178-8695, probe k_nested_read). An `Object` local
//!   assigned from a string is a copy of a runtime-managed reference (28.9), so it must keep the string
//!   alive after the inner fresh `Split` array of each outer pass is released. The program reads the
//!   local after that point; the last assignment is the inner loop variable, which is `x` itself: 690.
module Conf;

public class Program
  public static method Read(x: string): int
    using var arr := new Array<string>();
    arr.Add(x);
    arr.Add(x);
    var o: Object := "";
    for var a in arr do
      for var b in x.Split(',') do
        o := a;
        o := b;
      end for;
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
