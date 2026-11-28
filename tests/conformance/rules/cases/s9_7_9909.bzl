//! case: s9_7_9909
//! doc: spec
//! section: 9.7
//! title: one generic method instantiated at int, string, string? and a record keeps each value
//! rule: a field is classified by the type its declaration gives it, after substitution at the
//!   instantiation
//! cites: 9.7, 28.9, 14.1
//! expect: run
//! output: 19912
//! notes: Harvested from the #9826 review (r43-rev-c255-9826, probe g01_mixed_all). Put<int>(i) adds
//!   i for i = 0..199: 19900. The last Put<string>("p199") is 4 characters, the last
//!   Put<string?>("q199") is 4, the last Put<RS>(new RS("r199", 199)) has a 4-character string:
//!   19900 + 4 + 4 + 4 = 19912.
module Conf;

public record RS(s: string, k: int);
public record RG<T>(v: T, k: int);

public class Sink
  public property KeepG: RG<string> := new RG<string>("", 0);
  public property KeepGN: RG<string?> := new RG<string?>(null, 0);
  public property KeepGR: RG<RS> := new RG<RS>(new RS("", 0), 0);
end Sink;

public class Program
  public static readonly K: Sink := new Sink();

  public static method Put<T>(v: T): RG<T> => new RG<T>(v, 2);

  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 200 do
      var a := Put<int>(i);
      t := t + a.v;
      K.KeepG := Put<string>("p" + i.ToString());
      var sn: string? := "q" + i.ToString();
      K.KeepGN := Put<string?>(sn);
      K.KeepGR := Put<RS>(new RS("r" + i.ToString(), i));
      i := i + 1;
    end;
    Console.WriteLine(t + K.KeepG.v.Length + K.KeepGN.v!.Length + K.KeepGR.v.s.Length);
    return 0;
  end Main;
end Program;
