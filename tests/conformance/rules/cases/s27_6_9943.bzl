//! case: s27_6_9943
//! doc: spec
//! section: 27.6
//! title: a bound method reference over a choice with record payloads answers from the copied payloads
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers, by copy for value-shaped receivers — a record, an enum, a copyable choice,
//! cites: 27.6, 35.2
//! expect: run
//! output: 3500
//! notes: Harvested from the #9363 review (r43-rev-m168-9363, p06_record_payload). Sh is a copyable choice
//!   (record payloads of ints). Trace: Dot(Pt(1, 2)).Sum is 1 + 2 = 3; Line(Pt(10, 20), Pt(30, 40)).Sum is
//!   a.x + b.y = 10 + 40 = 50; Nada.Sum is 0; so 3 * 1000 + 50 * 10 + 0 = 3500.
module Conf;

public record Pt(x: int, y: int);

public choice Sh Dot(p: Pt), Line(a: Pt, b: Pt), Nada;
  public method Sum(): int => (case this of Dot(p) => p.x + p.y, Line(a, b) => a.x + b.y, Nada => 0);
end Sh;

public class Program
  private static method Mk(v: Sh): () -> int
    var f: () -> int := v.Sum;
    return f;
  end Mk;

  public static method Main()
    var a := Mk(Sh.Dot(new Pt(1, 2)));
    var b := Mk(Sh.Line(new Pt(10, 20), new Pt(30, 40)));
    var c := Mk(Sh.Nada);
    Console.WriteLine(a() * 1000 + b() * 10 + c());
  end Main;
end Program;
