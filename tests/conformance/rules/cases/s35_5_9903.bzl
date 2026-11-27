//! case: s35_5_9903
//! doc: spec
//! section: 35.5
//! title: a whole-value binding of a choice parameter stored in a class field outlives the parameter
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references (`string`/runtime-managed payloads)
//! cites: 35.5, 19.3, 28.9
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9588 review (r43-rev-m240-9588, p13_whole_binding). The arm `var w` binds the
//!   whole value of a value-like choice, a copy sharing the string payload, and stores it in a class field
//!   the caller holds. After each inner block the stored choice must still read: its payload is the
//!   5-character "p" plus four digits. Trace per iteration: Use returns 1, the read adds 5; 200 iterations:
//!   1200.
module Conf;

public choice Tag Num(k: int), Named(n: string);
end Tag;

public class Holder
  public _t: Tag := Tag.Num(0);
end Holder;

public class Program
  public static method Use(a: Tag, h: Holder): int
    case a of var w => h._t := w end case;
    return 1;
  end Use;

  public static method Main()
    using var h := new Holder();
    var i := 0;
    var total := 0;
    while i < 200 do
      do
        var s := Tag.Named("p" + (i + 1000).ToString());
        total := total + Program.Use(s, h);
      end;
      total := total + (case h._t of Named(q) => q.Length, Num(k) => 0);
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
