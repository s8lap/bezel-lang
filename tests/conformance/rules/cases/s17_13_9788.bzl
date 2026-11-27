//! case: s17_13_9788
//! doc: spec
//! section: 17.13
//! title: a record local with a string component discarded is still readable after the discard
//! rule: **Any other result makes the discard purely cosmetic.**
//! cites: 17.13, 9.7, 28.9
//! expect: run
//! stdout: 20590
//! notes: Harvested from the #9538 review (r43-rev-c162-9538, probe s3/q4_rec_only; the review measured
//!   the record shape as fixed by the same change). A record is a value type, so its discard is
//!   cosmetic; Name and X are read after it. Name length 1 + digits(i) sums to 690 over i in
//!   0..199, X sums to 19900: 20590. Leak-only on base.
module Conf;

public record Pt(Name: string, X: int);

public class Program
  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var p := new Pt("n" + i.ToString(), i);
      _ := p;
      t := t + p.Name.Length + p.X;
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
