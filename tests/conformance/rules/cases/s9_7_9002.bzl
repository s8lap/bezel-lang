//! case: s9_7_9002
//! doc: spec
//! section: 9.7
//! title: a caller parameter still reads as its own string after a record ctor rebinds
//!   its copy
//! rule: Reference-typed fields in records are always borrows; the record does not own
//!   what they point to.
//! cites: 9.7, 28.9, 22.3
//! expect: run
//! output: 1290
//!   3
//! issue: 9821
module Conf;
// trace: RD(s) rebinds the constructor's parameter to "lit", copies it to x and stores x; Put then reads
// trace: its own s (length 1 + digits of i) plus the stored 3 characters; the final stored length is 3.
// trace: Sum over i = 0..199 is 1290

public record RD
  public readonly property S: string;
  public constructor(s: string)
    s := "lit";
    var x := s;
    S := x;
  end constructor;
end RD;
public class Sink
  public property KeepD: RD := new RD("");
end Sink;
public class Program
  public static readonly K: Sink := new Sink();
  public static method Put(s: string): int
    K.KeepD := new RD(s);
    return s.Length + K.KeepD.S.Length;
  end Put;
  public static method Main()
    var i := 0;
    var tot := 0;
    while i < 200 do
      tot := tot + Put("p" + i.ToString());
      i := i + 1;
    end;
    Console.WriteLine(tot);
    Console.WriteLine(K.KeepD.S.Length);
  end Main;
end Program;
