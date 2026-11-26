//! case: s28_9_9984
//! doc: spec
//! section: 28.9
//! title: an Object local assigned from a bang-asserted string field keeps the string alive
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 28.11
//! expect: run
//! stdout: 690
//! notes: Harvested from the #8695/#8696 review (r43-rev-m178-8695, probe e2_bangfield_read). An `Object`
//!   local assigned from a string is a copy of a runtime-managed reference (28.9), so it must keep the
//!   string alive after the assignment `o := this.SN!`. The program reads the local after that point; the
//!   field holds `x` itself, so the length is again 1 plus the digits of i: 690.
module Conf;

public class Holder
  public SN: string? := null;

  public method Read(x: string): int
    this.SN := x;
    var o: Object := "";
    o := this.SN!;
    return o.ToString().Length;
  end Read;
end Holder;

public class Program
  public static method Main(): int
    var total := 0;
    for var i in 0 ..< 200 do
      var h := new Holder();
      var x := "s" + i.ToString();
      total := total + h.Read(x);
    end for;
    Console.WriteLine(total);
    return 0;
  end Main;
end Program;
