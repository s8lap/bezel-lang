//! case: s35_5_9900
//! doc: spec
//! section: 35.5
//! title: a string payload read in a case arm of a choice parameter is a shared reference for reading
//! rule: For a value-like choice, payload bindings are copies (value payloads) or shared references (`string`/runtime-managed payloads)
//! cites: 35.5, 19.3, 28.9
//! expect: run
//! stdout: 1400
//! notes: Harvested from the #9588 review (r43-rev-m240-9588, p17_ro_interp_cmp). The arm reads the `string`
//!   payload `n` only to build a new string. Trace per iteration: `n` is "p" plus the four digits of
//!   i + 1000, 5 characters; "x" + n + "y" is 7 characters; the unused second parameter is a payload-free
//!   number case. 200 iterations: 1400.
module Conf;

public choice Tag Num(k: int), Named(n: string);
  public static method Use(a: Tag, b: Tag): int
    => (case a of Named(n) => ("x" + n + "y").Length, Num(k) => k);
end Tag;

public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      do
        var s := Tag.Named("p" + (i + 1000).ToString());
        var t := Tag.Num(i);
        total := total + Tag.Use(s, t);
      end;
      i := i + 1;
    end;
    Console.WriteLine(total);
  end Main;
end Program;
