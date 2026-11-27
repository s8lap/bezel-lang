//! case: s35_5_9902
//! doc: spec
//! section: 35.5
//! title: a string payload bound in a case arm and stored in a class field stays readable afterwards
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references (`string`/runtime-managed payloads)
//! cites: 35.5, 19.3, 28.9
//! expect: run
//! stdout: 1200
//! notes: Harvested from the #9588 review (r43-rev-m240-9588, p01_store_strfield). The arm binds the payload
//!   as a shared reference to the string and stores it in the field of a class instance the caller still
//!   holds; the choice values go out of scope at the end of each inner block, but the stored string is
//!   shared, not copied out of the choice's storage, so its length is still readable. Trace per iteration:
//!   Use returns 1; the field then holds "p" plus four digits, 5 characters; 6 per iteration, 200
//!   iterations: 1200.
module Conf;

public class Holder
  public _s: string := "";
end Holder;

public choice Tag Num(k: int), Named(n: string);
  public static method Use(a: Tag, h: Holder): int
    case a of Named(n) => h._s := n, Num(k) => () end case;
    return 1;
  end Use;
end Tag;

public class Program
  public static method Main()
    using var h := new Holder();
    var i := 0;
    var total := 0;
    while i < 200 do
      do
        var s := Tag.Named("p" + (i + 1000).ToString());
        total := total + Tag.Use(s, h);
      end;
      total := total + h._s.Length;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
