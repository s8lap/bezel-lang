//! case: s28_3_9924
//! doc: spec
//! section: 28.3
//! title: discarded choice constructions around payload records shared with live locals keep them
//!   intact
//! rule: is reclaimed automatically once the expression that produced it is finished with it
//! cites: 28.3.11, 21.9
//! expect: run
//! output: keepmex
//!   ksks
//! notes: Harvested from the #9517 review (r43-rev-m213-9517, probe m_choice_rec). The discarded
//!   W.Boxed and W.Two constructions mix fresh payload records with the live local keep and the live
//!   string ks; only the unnamed temporaries are reclaimed once the statement is done, so keep and ks
//!   still read keepmex and ksks afterwards.
module Conf;

public record P(s: string, n: int);

public choice W
  Boxed(p: P),
  Two(a: P, b: string),
  None;
end W;

public class Program
  public static method Main()
    var keep := new P("keepme" + "x", 1);
    var ks := "ks" + "ks";
    var i := 0;
    while i < 200 do
      W.Boxed(new P("p" + i.ToString(), 1));
      _ := W.Two(new P("p" + i.ToString(), 1), "q" + i.ToString());
      W.Boxed(keep);
      _ := W.Two(keep, ks);
      W.Two(new P(ks, 1), "z" + i.ToString());
      i := i + 1;
    end while;
    Console.WriteLine(keep.s);
    Console.WriteLine(ks);
  end Main;
end Program;
